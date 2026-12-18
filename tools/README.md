# Private FeatherS3 Neo releases

[neo_ota.py](neo_ota.py) builds a signed release for one [FeatherS3 Neo](../firmware/FeatherS3Neo/README.md). Keep the build machine, release directory and backups private. The application contains Wi-Fi, MQTT and download credentials. Use a separate release root and token for each display.

## Set up once

Use Python 3.12 or later with `cryptography`, [Arduino CLI](https://docs.arduino.cc/arduino-cli/commands-reference/arduino-cli_compile/) 1.x, Arduino-ESP32 3.3.11 and the libraries in the Neo build guide. Start from a private copy of the two sibling sketches with the normal `arduino_secrets.h` and authenticated MQTT over TLS. Keep everything under an account-only, unsynced directory outside Git.

In PowerShell from the repository, adjust the private sketch directory and DNS name. Use a name the Neo can resolve on the LAN, or configure the fixed address described below.

```powershell
$private = Join-Path $env:LOCALAPPDATA 'HA-eInk'
$root = Join-Path $private 'neo-ota'
$sketches = Join-Path $private 'sketches'
$cli = 'arduino-cli'
py -3.14 -m pip install cryptography
py -3.14 -B tools/neo_ota.py init --root $root --host ota.home.arpa
Copy-Item -LiteralPath "$root\ota_credentials.h" -Destination "$sketches\FeatherS3Neo\ota_credentials.h"
```

Choose a strong passphrase at the prompt. The new root contains the following files.

| Location | Purpose |
| --- | --- |
| `offline/` | Encrypted P-256 signing key, separate encrypted CA key and public CA certificate. Back up and keep offline except during signing or renewal. |
| `ota_credentials.h` | Public signing key, trusted CA, fixed HTTPS origin and secret device token. |
| `server/` | HTTPS certificate and key, token, DNS name, port and release files. Only this directory is needed on the serving computer. |

Add the following line to the private Neo's `arduino_secrets.h`.

```cpp
#include "ota_credentials.h"
```

If the Neo cannot resolve the server name, use a stable LAN address for routing. After the include, override the URL and set the [certificate name IDF verifies](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/protocols/esp_http_client.html). Use the exact name supplied to `init --host` and the same port.

```cpp
#undef HA_EINK_OTA_BASE_URL
#define HA_EINK_OTA_BASE_URL "https://192.168.1.10:8443"
#define HA_EINK_OTA_TLS_NAME "ota.home.arpa"
```

## Compile, sign and install

Choose an unused positive build number greater than every prior one for this display, up to 2147483647. Keep the numbered release directories in the build root as its history. Run one build at a time. Use `--cli` to select an executable outside PATH, `--config` for a custom Arduino CLI configuration and `--jobs` to limit parallel compilers.

```powershell
py -3.14 -B tools/neo_ota.py build --root $root --sketches $sketches --cli $cli --build 1 --usb
```

For a Windows Arduino IDE 2 installation with a separate HA-eInk sketchbook, the equivalent command might look like this.

```powershell
$cli = "$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
py -3.14 -B tools/neo_ota.py build --root $root --sketches $sketches --cli $cli --config "$private\arduino-cli.yaml" --jobs 10 --build 1 --usb
```

The first installation requires USB. The optional `--usb` keeps a private Arduino upload directory for recovery. Substitute the actual port and keep a copy of a known-good build.

```powershell
& $cli upload --fqbn esp32:esp32:um_feathers3neo:PartitionScheme=default_8MB --port COM28 --input-dir "$root\usb\1" "$sketches\FeatherS3Neo"
```

For a subsequent release, refresh the private sketch sources and retain both private headers. Check-ins default to 60 seconds. The following example changes to 900 seconds after the update.

```powershell
py -3.14 -B tools/neo_ota.py build --root $root --sketches $sketches --cli $cli --build 2 --interval 900
```

The builder verifies the partition layout, [ESP32-S3 image header and digest](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/firmware-image-format.html), 3,342,336-byte slot limit and installer build marker. It signs the exact ASCII manifest including its final newline with [ECDSA P-256 and SHA-256](https://cryptography.io/en/latest/hazmat/primitives/asymmetric/ec/). Each `server/releases/<build>/` contains only `manifest.json`, the detached DER `manifest.sig` and `FeatherS3Neo.ino.bin`. A dry-run build cannot be signed. Check `compile.log` privately if compilation fails.

## Offer a release during check-in

If serving elsewhere, copy the private `server` directory over a trusted channel to that host. Bind to the host's private LAN IPv4 address. The default port is 8443. Restrict the firewall to the Neo, never forward this port to the internet, and run this [temporary server](https://docs.python.org/3/library/http.server.html) only for the update window.

```powershell
py -3.14 -B tools/neo_ota.py serve --server "$root\server" --bind 192.168.1.10
```

Queue the same build number in [Home Assistant](../home-assistant/neo-ota.md). Keep the host awake until the display reports a result, then press Ctrl+C. The server requires TLS and the device's bearer token on each GET. The device checks the release signature independently.

The server certificate lasts one year. Before it expires, run `py -3.14 -B tools/neo_ota.py renew --root $root` on the signing computer, replace the server's `https.pem` with the renewed copy and restart the server. The CA lasts ten years. Plan a trusted firmware update or a USB upload before replacing the CA, DNS name, token or signing key.

## Local checks

Run `py -3.14 -B tests/test_neo_ota_release.py -v` from the repository. Tests use temporary keys, synthetic app bytes, a simulated Arduino CLI and a loopback HTTPS client.
