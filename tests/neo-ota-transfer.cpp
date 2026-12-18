// Host C++17, ArduinoJson 7. Exercise transfer control flow using fake IDF
// calls. The release tooling tests the actual signature algorithm separately.
#include <ArduinoJson.h>
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string>

constexpr int ESP_OK = 0, ESP_ERR_INVALID_STATE = 1;
constexpr int ESP_PARTITION_TYPE_DATA = 1, ESP_PARTITION_SUBTYPE_DATA_OTA = 0,
              ESP_PARTITION_SUBTYPE_APP_OTA_0 = 16, ESP_PARTITION_SUBTYPE_APP_OTA_1 = 17;
struct esp_partition_t { uint32_t address, size, subtype; };
esp_partition_t otaData{0xe000, 0x2000, 0}, slot0{0x10000, 0x330000, 16}, slot1{0x340000, 0x330000, 17};
const esp_partition_t* running = &slot0;
const esp_partition_t* bootSlot = &slot0;
auto esp_partition_find_first(int, int, const char*) { return &otaData; }
auto esp_ota_get_running_partition() { return running; }
auto esp_ota_get_boot_partition() { return bootSlot; }
auto esp_ota_get_next_update_partition(const esp_partition_t* p) { return p == &slot0 ? &slot1 : &slot0; }

#define HA_EINK_OTA_TLS_NAME "neo.local"
const char* HA_EINK_OTA_BASE_URL = "https://192.168.1.10:444";
const char HA_EINK_OTA_TOKEN[] = "test", OTA_CA_CERT[] = "ca", OTA_PUBLIC_KEY[] = "p256";
const std::string hashText = "01ab" + std::string(60, '0');
const std::string validManifest = "{\"board\":\"um_feathers3neo\",\"build\":7,\"sha256\":\"" +
    hashText + "\",\"size\":2049,\"v\":1}\n";
std::string manifestBytes = validManifest, signatureBytes = "signature", image(2049, 'A');

uint32_t millis() { return 10; }
void delay(int) { assert(false); }
constexpr int SHUT_RDWR = 2;
bool timedOut;
void shutdown(int fd, int how) { assert(fd == 42 && how == SHUT_RDWR); timedOut = true; }
struct esp_timer_create_args_t { void (*callback)(void*); void* arg; const char* name; };
using esp_timer_handle_t = esp_timer_create_args_t*;
esp_timer_create_args_t timer;
bool armed;
int esp_timer_create(const esp_timer_create_args_t* args, esp_timer_handle_t* out) {
  assert(!armed);
  timer = *args;
  *out = &timer;
  return ESP_OK;
}
int esp_timer_start_once(esp_timer_handle_t, uint64_t us) {
  assert(us == 15000000 || us == 120000000);
  timedOut = false;
  armed = true;
  return ESP_OK;
}
int esp_timer_stop(esp_timer_handle_t) {
  armed = false;
  return timedOut ? ESP_ERR_INVALID_STATE : ESP_OK;
}
void esp_timer_delete(esp_timer_handle_t) { assert(!armed); }

constexpr int HTTP_TRANSPORT_OVER_SSL = 2;
struct esp_http_client_config_t {
  const char* url;
  const char* cert_pem;
  const char* common_name;
  int transport_type, timeout_ms;
  bool disable_auto_redirect, skip_cert_common_name_check;
};
struct Response {
  const std::string* body;
  size_t pos;
  int status = 200;
  bool chunked, truncate, expire;
} response{};
using esp_http_client_handle_t = Response*;
int requests;
auto esp_http_client_init(const esp_http_client_config_t* config) {
  ++requests;
  assert(!response.body && config->disable_auto_redirect && config->timeout_ms > 0);
  assert(config->transport_type == HTTP_TRANSPORT_OVER_SSL && config->cert_pem == OTA_CA_CERT);
  assert(!config->skip_cert_common_name_check && !strcmp(config->common_name, "neo.local"));
  const std::string url = config->url, prefix = "https://192.168.1.10:444/7/";
  if (url == prefix + "manifest.json") response.body = &manifestBytes;
  else if (url == prefix + "manifest.sig") response.body = &signatureBytes;
  else {
    assert(url == prefix + "FeatherS3Neo.ino.bin");
    response.body = &image;
  }
  response.pos = 0;
  return &response;
}
int esp_http_client_get_transport_type(Response*) { return HTTP_TRANSPORT_OVER_SSL; }
int esp_http_client_set_header(Response*, const char* name, const char* value) {
  assert(!strcmp(name, "Authorization") && !strcmp(value, "Bearer test"));
  return ESP_OK;
}
int esp_http_client_open(Response*, int len) { assert(!len); return ESP_OK; }
int esp_http_client_get_socket(Response*) { return 42; }
int64_t esp_http_client_fetch_headers(Response* r) { return r->body->size(); }
int esp_http_client_get_status_code(Response* r) { return r->status; }
bool esp_http_client_is_chunked_response(Response* r) { return r->chunked; }
int esp_http_client_read(Response* r, char* out, int len) {
  assert(armed && r->pos + len <= r->body->size());
  if (r->expire) timer.callback(timer.arg);
  if (r->truncate && r->pos > r->body->size() / 2) return 0;
  if (len > 41) len = 41;
  memcpy(out, r->body->data() + r->pos, len);
  r->pos += len;
  return len;
}
bool esp_http_client_is_complete_data_received(Response* r) { return r->pos == r->body->size(); }
void esp_http_client_cleanup(Response* r) { assert(!armed); r->body = nullptr; }

constexpr int MBEDTLS_ECP_DP_SECP256R1 = 4, MBEDTLS_PK_ECDSA = 5, MBEDTLS_MD_SHA256 = 6;
struct mbedtls_pk_context {};
void mbedtls_pk_init(mbedtls_pk_context*) {}
void mbedtls_pk_free(mbedtls_pk_context*) {}
int mbedtls_sha256(const uint8_t* msg, size_t len, uint8_t* out, int) {
  assert(len == manifestBytes.size() && !memcmp(msg, manifestBytes.data(), len));
  *out = 123;
  return 0;
}
int mbedtls_pk_parse_public_key(mbedtls_pk_context*, const uint8_t* key, size_t len) {
  assert(len == sizeof(OTA_PUBLIC_KEY) && !memcmp(key, OTA_PUBLIC_KEY, len));
  return 0;
}
bool mbedtls_pk_can_do(mbedtls_pk_context*, int type) { return type == MBEDTLS_PK_ECDSA; }
int mbedtls_pk_ec(mbedtls_pk_context) { return 1; }
int mbedtls_ecp_keypair_get_group_id(int) { return MBEDTLS_ECP_DP_SECP256R1; }
int mbedtls_pk_verify(mbedtls_pk_context*, int alg, const uint8_t* digest, size_t len,
                      const uint8_t* signature, size_t count) {
  assert(alg == MBEDTLS_MD_SHA256 && *digest == 123 && len == 32);
  return count == 9 && !memcmp(signature, "signature", 9) ? 0 : -1;
}
using mbedtls_sha256_context = std::string;
void mbedtls_sha256_init(std::string*) {}
int mbedtls_sha256_starts(std::string*, int) { return 0; }
int mbedtls_sha256_update(std::string* hash, const uint8_t* buf, size_t len) {
  hash->append(reinterpret_cast<const char*>(buf), len);
  return 0;
}
int mbedtls_sha256_finish(std::string* hash, uint8_t* out) {
  memset(out, 0, 32);
  out[0] = *hash == std::string(2049, 'A') ? 1 : 0;
  out[1] = 0xab;
  return 0;
}
void mbedtls_sha256_free(std::string*) {}

using esp_ota_handle_t = int;
bool power = true, failWrite, failEnd;
int starts, aborts, ends;
std::string flash;
bool powerOk() { return power; }
int esp_ota_begin(const esp_partition_t* p, uint32_t size, int* handle) {
  assert(power && p != running && size == 2049);
  ++starts;
  flash.clear();
  *handle = 11;
  return ESP_OK;
}
int esp_ota_write(int h, const void* chunk, size_t n) {
  assert(h == 11 && n && n <= 1024);
  flash.append(static_cast<const char*>(chunk), n);
  return failWrite ? -1 : ESP_OK;
}
void esp_ota_abort(int h) { assert(h == 11); ++aborts; }
int esp_ota_end(int h) { assert(h == 11 && flash == image); ++ends; return failEnd ? -1 : ESP_OK; }

#include "../firmware/HAeInk/NeoOtaTransfer.h"

int main() {
  using namespace neoOta;
  Manifest manifest{};
  bool transient;
  auto check = [&]() { return preflight(7, manifest, transient); };
  bootSlot = &slot1;
  assert(check() && !transient);
  running = &slot1;
  assert(nextSlot() == &slot0);
  running = bootSlot = &slot0;
  slot1.size--;
  assert(check() && !transient);
  slot1.size++;
  HA_EINK_OTA_BASE_URL = "http://neo.local";
  assert(check() && !requests);
  HA_EINK_OTA_BASE_URL = "https://192.168.1.10:444";
  response.status = 302;
  assert(check() && !transient && requests == 1);
  response.status = 503;
  assert(check() && transient);
  response.status = 200;
  response.chunked = true;
  assert(check() && !transient);
  response.chunked = false;
  response.expire = true;
  assert(check() && transient && timedOut);
  response.expire = false;
  signatureBytes[0] = 'x';
  assert(!strcmp(check(), "bad_signature") && !transient);
  signatureBytes[0] = 's';
  for (std::string invalid : {
      validManifest + "{}", std::string(validManifest).replace(10, 15, "featheresp32"),
      std::string(validManifest).replace(validManifest.find(":7"), 2, ":8"),
      std::string(validManifest).replace(validManifest.find("01ab"), 4, "01AB"),
      std::string(validManifest).replace(validManifest.find("2049"), 4, "3342337")}) {
    manifestBytes = invalid;
    assert(check() && !transient && !manifest.size);
  }
  manifestBytes = validManifest;
  assert(!check() && manifest.size == 2049 && manifest.build == 7 && !starts);
  assert(download(manifest, running, powerOk));
  auto install = [&]() { return download(manifest, &slot1, powerOk); };
  image.pop_back();
  assert(install());
  image += 'A';
  power = false;
  assert(install() && !starts);
  power = true;
  response.truncate = true;
  assert(install() && aborts == 1);
  response.truncate = false;
  failWrite = true;
  assert(install() && aborts == 2);
  failWrite = false;
  image.back() = 'B';
  assert(!strcmp(install(), "bad_digest") && aborts == 3 && !ends);
  image.back() = 'A';
  failEnd = true;
  assert(install() && ends == 1 && aborts == 3);
  failEnd = false;
  assert(!install() && starts == 5 && ends == 2 && aborts == 3 && !response.body && !armed);
}
