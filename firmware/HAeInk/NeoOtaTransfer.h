#pragma once

#include <ArduinoJson.h>
#include <atomic>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef ARDUINO
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <esp_timer.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <sys/socket.h>
#if !CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE
#error "Neo OTA requires firmware rollback support"
#endif
#endif

namespace neoOta {
struct Manifest {
  uint32_t build, size;
  uint8_t sha256[32];
};

// Pin the same default_8MB partition layout used to build and sign releases.
// A pending boot selection must never be overwritten by a second request.
inline const esp_partition_t* nextSlot() {
  const auto* data = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                              ESP_PARTITION_SUBTYPE_DATA_OTA, nullptr);
  const auto* current = esp_ota_get_running_partition();
  const auto* boot = esp_ota_get_boot_partition();
  if (!data || data->address != 0xe000 || data->size != 0x2000 ||
      !current || !boot || boot->address != current->address) return nullptr;
  const auto* next = esp_ota_get_next_update_partition(current);
  if (!next || current->size != 0x330000 || next->size != 0x330000) return nullptr;
  const auto* first = current->address < next->address ? current : next;
  const auto* second = first == current ? next : current;
  if (first->address != 0x10000 || first->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_0 ||
      second->address != 0x340000 || second->subtype != ESP_PARTITION_SUBTYPE_APP_OTA_1)
    return nullptr;
  return next;
}

namespace transfer {
// Each HTTPS request has an inactivity timeout and a separate wall-clock
// limit. IDF can loop inside a single header/body read when a peer trickles
// bytes. End that read by shutting down the socket. The client still owns it.
class Request {
 public:
  Request() = default;
  Request(const Request&) = delete;
  Request& operator=(const Request&) = delete;
  ~Request() {
    if (timer) {
      if (armed && esp_timer_stop(timer) == ESP_ERR_INVALID_STATE) {
        // A dispatched callback may still be using this object and socket.
        while (!expired.load()) delay(1);
      }
      esp_timer_delete(timer);
    }
    if (client) esp_http_client_cleanup(client);
  }

  const char* open(uint32_t build, const char* file, uint32_t maxSize,
                   uint32_t budgetMs, bool& transient) {
    transient = false;
    const char* origin = HA_EINK_OTA_BASE_URL;
    const char* token = HA_EINK_OTA_TOKEN;
    if (strncmp(origin, "https://", 8) || !origin[8] ||
        strpbrk(origin + 8, "/?#@ \r\n\t") || !token[0] || strpbrk(token, "\r\n") ||
        !OTA_CA_CERT[0]) return "ota_config";
    char url[256], auth[160];
    const int n = snprintf(url, sizeof(url), "%s/%lu/%s", origin, (unsigned long)build, file);
    const int a = snprintf(auth, sizeof(auth), "Bearer %s", token);
    if (n <= 0 || size_t(n) >= sizeof(url) || a <= 0 || size_t(a) >= sizeof(auth))
      return "ota_config";

    esp_http_client_config_t config{};
    config.url = url;
    config.cert_pem = OTA_CA_CERT;
#ifdef HA_EINK_OTA_TLS_NAME
    // A fixed LAN IP can route to a server with a DNS certificate.
    // IDF still verifies the named peer against the private CA.
    config.common_name = HA_EINK_OTA_TLS_NAME;
#endif
    config.transport_type = HTTP_TRANSPORT_OVER_SSL;
    config.timeout_ms = 6000;
    config.disable_auto_redirect = true;
    const uint32_t started = millis();
    client = esp_http_client_init(&config);
    if (!client || esp_http_client_get_transport_type(client) != HTTP_TRANSPORT_OVER_SSL ||
        esp_http_client_set_header(client, "Authorization", auth) != ESP_OK)
      return "https_init";
    transient = true;
    if (esp_http_client_open(client, 0) != ESP_OK) return "https_connect";
    socketFd = esp_http_client_get_socket(client);
    esp_timer_create_args_t args{};
    args.callback = timeout;
    args.arg = this;
    args.name = "ota_http";
    const uint32_t elapsed = millis() - started;
    if (elapsed >= budgetMs || socketFd < 0 || esp_timer_create(&args, &timer) != ESP_OK ||
        esp_timer_start_once(timer, (budgetMs - elapsed) * 1000ULL) != ESP_OK)
      return "https_timeout";
    armed = true;
    const int64_t bytes = esp_http_client_fetch_headers(client);
    if (bytes < 0 || expired.load()) return "https_headers";
    const int status = esp_http_client_get_status_code(client);
    transient = status == 408 || status == 429 || status >= 500;
    if (status != 200) return "http_status";
    if (!bytes || bytes > maxSize || esp_http_client_is_chunked_response(client))
      return "http_length";
    length = uint32_t(bytes);
    return nullptr;
  }

  bool read(uint8_t* out, size_t bytes) {
    while (bytes && !expired.load()) {
      const int n = esp_http_client_read(client, reinterpret_cast<char*>(out), int(bytes));
      if (n <= 0 || size_t(n) > bytes) return false;
      bytes -= n;
      out += n;
    }
    return !bytes && !expired.load();
  }
  bool complete() const {
    return !expired.load() && esp_http_client_is_complete_data_received(client);
  }

  uint32_t length = 0;

 private:
  static void timeout(void* arg) {
    auto& self = *static_cast<Request*>(arg);
    shutdown(self.socketFd, SHUT_RDWR);
    self.expired.store(true);
  }
  esp_http_client_handle_t client = nullptr;
  esp_timer_handle_t timer = nullptr;
  int socketFd = -1;
  bool armed = false;
  std::atomic<bool> expired{false};
};

template<size_t N>
const char* metadata(uint32_t build, const char* file, uint8_t (&buffer)[N],
                     size_t& length, bool& transient) {
  Request request;
  if (auto error = request.open(build, file, N, 15000, transient)) return error;
  length = request.length;
  if (!request.read(buffer, length) || !request.complete()) {
    transient = true;
    return "metadata_read";
  }
  return nullptr;
}

inline bool authentic(const uint8_t* json, size_t size, const uint8_t* sig, size_t sigSize) {
  uint8_t digest[32];
  mbedtls_pk_context key;
  mbedtls_pk_init(&key);
  const auto* pem = reinterpret_cast<const unsigned char*>(OTA_PUBLIC_KEY);
  const bool ok = mbedtls_sha256(json, size, digest, 0) == 0 &&
      mbedtls_pk_parse_public_key(&key, pem, strlen(OTA_PUBLIC_KEY) + 1) == 0 &&
      mbedtls_pk_can_do(&key, MBEDTLS_PK_ECDSA) && mbedtls_pk_ec(key) &&
      mbedtls_ecp_keypair_get_group_id(mbedtls_pk_ec(key)) == MBEDTLS_ECP_DP_SECP256R1 &&
      mbedtls_pk_verify(&key, MBEDTLS_MD_SHA256, digest, sizeof(digest), sig, sigSize) == 0;
  mbedtls_pk_free(&key);
  return ok;
}

inline bool decode(const uint8_t* json, size_t length, uint32_t build, Manifest& out) {
  JsonDocument doc;
  if (deserializeJson(doc, json, length, DeserializationOption::NestingLimit(1)) ||
      !doc["size"].is<uint32_t>() || !doc["size"].as<uint32_t>()) return false;
  const auto hex = doc["sha256"].as<JsonString>();
  if (hex.size() != 64) return false;
  Manifest parsed{build, doc["size"].as<uint32_t>(), {}};
  for (size_t i = 0; i < 64; ++i) {
    const char c = hex.c_str()[i];
    const int digit = c >= '0' && c <= '9' ? c - '0' :
                      c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (digit < 0) return false;
    parsed.sha256[i / 2] = uint8_t((parsed.sha256[i / 2] << 4) | digit);
  }
  // Enforce the signer's canonical format, including the target, job build,
  // final LF and absence of duplicate fields or trailing JSON.
  char canonical[192];
  const int n = snprintf(canonical, sizeof(canonical),
      "{\"board\":\"um_feathers3neo\",\"build\":%lu,\"sha256\":\"%s\",\"size\":%lu,\"v\":1}\n",
      (unsigned long)build, hex.c_str(), (unsigned long)parsed.size);
  if (n <= 0 || size_t(n) >= sizeof(canonical) || size_t(n) != length ||
      memcmp(json, canonical, length)) return false;
  out = parsed;
  return true;
}
}  // namespace transfer

inline const char* preflight(uint32_t build, Manifest& out, bool& transient) {
  out = {};
  transient = false;
  if (!build || build > INT32_MAX) return "invalid_build";
  const auto* target = nextSlot();
  if (!target) return "partition_layout";
  uint8_t json[512], sig[72];
  size_t size, sigSize;
  if (auto error = transfer::metadata(build, "manifest.json", json, size, transient)) return error;
  if (auto error = transfer::metadata(build, "manifest.sig", sig, sigSize, transient)) return error;
  if (!transfer::authentic(json, size, sig, sigSize)) return "bad_signature";
  Manifest parsed{};
  if (!transfer::decode(json, size, build, parsed)) return "bad_manifest";
  if (parsed.size > target->size) return "image_too_large";
  out = parsed;
  return nullptr;
}

// The caller records the pending build and selects the boot partition only
// after this returns success. A partial download leaves the running app intact.
inline const char* download(const Manifest& manifest, const esp_partition_t* target,
                            bool (*powerOk)()) {
  if (!target || target != nextSlot() || !manifest.size || manifest.size > target->size)
    return "partition_layout";
  transfer::Request request;
  bool transient;
  if (auto error = request.open(manifest.build, "FeatherS3Neo.ino.bin", manifest.size,
                                120000, transient)) return error;
  if (request.length != manifest.size) return "http_length";
  if (!powerOk || !powerOk()) return "power";
  esp_ota_handle_t handle;
  if (esp_ota_begin(target, manifest.size, &handle) != ESP_OK) return "ota_begin";

  uint8_t chunk[1024], digest[32];
  mbedtls_sha256_context hash;
  mbedtls_sha256_init(&hash);
  const char* error = mbedtls_sha256_starts(&hash, 0) ? "sha256" : nullptr;
  size_t left = manifest.size;
  while (!error && left) {
    const size_t bytes = left < sizeof(chunk) ? left : sizeof(chunk);
    if (!request.read(chunk, bytes)) error = "image_read";
    else if (mbedtls_sha256_update(&hash, chunk, bytes)) error = "sha256";
    else if (esp_ota_write(handle, chunk, bytes) != ESP_OK) error = "ota_write";
    left -= bytes;
  }
  if (!error && !request.complete()) error = "image_read";
  if (!error && (mbedtls_sha256_finish(&hash, digest) ||
                 memcmp(digest, manifest.sha256, sizeof(digest)))) error = "bad_digest";
  mbedtls_sha256_free(&hash);
  if (error) {
    esp_ota_abort(handle);
    return error;
  }
  // esp_ota_end consumes the handle even on image validation failure.
  return esp_ota_end(handle) == ESP_OK ? nullptr : "invalid_image";
}
}  // namespace neoOta
