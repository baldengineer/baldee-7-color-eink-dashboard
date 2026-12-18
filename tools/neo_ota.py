"""Build signed FeatherS3 Neo releases and temporarily serve one device on the LAN."""

import argparse
import csv
from datetime import UTC, datetime, timedelta
import getpass
import hashlib
import hmac
from http.server import BaseHTTPRequestHandler, HTTPServer
import ipaddress
import json
from pathlib import Path
import re
import secrets
import shutil
import ssl
import struct
import subprocess
from tempfile import TemporaryDirectory

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec


FQBN = "esp32:esp32:um_feathers3neo:PartitionScheme=default_8MB"
IMAGE = "FeatherS3Neo.ino.bin"
SLOT = 0x330000
MAX_BUILD = 2147483647
PEM = serialization.Encoding.PEM


def private(path):
    path = Path(path).expanduser().resolve()
    for folder in (path, *path.parents):
        if (folder / ".git").exists() or folder.name.lower().startswith(
            ("dropbox", "onedrive", "google drive", "icloud drive")
        ):
            raise ValueError("Use a private directory outside Git and cloud sync")
    return path


def write_private(path, data):
    with path.open("xb") as file:
        path.chmod(0o600)
        file.write(data)


def key_bytes(key, password=None):
    encryption = (serialization.BestAvailableEncryption(password) if password
                  else serialization.NoEncryption())
    return key.private_bytes(PEM, serialization.PrivateFormat.PKCS8, encryption)


def certificate(name, key, issuer, authority, days):
    now = datetime.now(UTC)
    subject = x509.Name([x509.NameAttribute(x509.NameOID.COMMON_NAME, name)])
    ca = issuer is None
    cert = (x509.CertificateBuilder()
            .subject_name(subject)
            .issuer_name(subject if ca else issuer.subject)
            .public_key(key.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now - timedelta(minutes=10))
            .not_valid_after(now + timedelta(days=days))
            .add_extension(x509.BasicConstraints(ca=ca, path_length=0 if ca else None), True)
            .add_extension(x509.KeyUsage(digital_signature=not ca, content_commitment=False,
                                         key_encipherment=False, data_encipherment=False,
                                         key_agreement=False, key_cert_sign=ca, crl_sign=ca,
                                         encipher_only=False, decipher_only=False), True)
            .add_extension(x509.SubjectKeyIdentifier.from_public_key(key.public_key()), False)
            .add_extension(x509.AuthorityKeyIdentifier.from_issuer_public_key(
                authority.public_key()), False))
    if not ca:
        cert = cert.add_extension(x509.SubjectAlternativeName([x509.DNSName(name)]), False)
        cert = cert.add_extension(x509.ExtendedKeyUsage([x509.ExtendedKeyUsageOID.SERVER_AUTH]), False)
    return cert.sign(authority, hashes.SHA256())


def initialize(root, host, port, password):
    if (not 1 <= port <= 65535 or len(host) > 64 or
            not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9.-]*[a-zA-Z]", host) or
            any(not label or label.startswith("-") or label.endswith("-")
                for label in host.split("."))):
        raise ValueError("Specify a LAN DNS name and valid port")
    if not password:
        raise ValueError("Use a nonempty signing passphrase")
    root.mkdir(mode=0o700, parents=True, exist_ok=False)
    offline, server = root / "offline", root / "server"
    offline.mkdir(mode=0o700)
    server.mkdir(mode=0o700)
    (server / "releases").mkdir(mode=0o700)
    signing = ec.generate_private_key(ec.SECP256R1())
    authority = ec.generate_private_key(ec.SECP256R1())
    ca = certificate("Neo OTA private CA", authority, None, authority, 3650)
    write_private(offline / "signing.pem", key_bytes(signing, password))
    write_private(offline / "ca-key.pem", key_bytes(authority, password))
    write_private(offline / "ca.pem", ca.public_bytes(PEM))
    write_private(server / "host", host.encode("ascii"))
    write_private(server / "port", str(port).encode("ascii"))
    token = secrets.token_urlsafe(32)
    write_private(server / "token", token.encode("ascii"))
    renew(root, password)
    public = signing.public_key().public_bytes(PEM, serialization.PublicFormat.SubjectPublicKeyInfo)
    header = f'''#pragma once
#define HA_EINK_OTA_BASE_URL "https://{host}:{port}"
#define HA_EINK_OTA_TOKEN "{token}"
static const char OTA_CA_CERT[] = R"PEM({ca.public_bytes(PEM).decode("ascii")})PEM";
static const char OTA_PUBLIC_KEY[] = R"PEM({public.decode("ascii")})PEM";
'''
    write_private(root / "ota_credentials.h", header.encode("ascii"))


def renew(root, password):
    offline, server = root / "offline", root / "server"
    ca = x509.load_pem_x509_certificate((offline / "ca.pem").read_bytes())
    signer = serialization.load_pem_private_key((offline / "ca-key.pem").read_bytes(), password)
    if signer.public_key() != ca.public_key():
        raise ValueError("Wrong CA key")
    key = ec.generate_private_key(ec.SECP256R1())
    cert = certificate((server / "host").read_text("ascii"), key, ca, signer, 365)
    with TemporaryDirectory(dir=server) as tmp:
        bundle = Path(tmp) / "https.pem"
        write_private(bundle, key_bytes(key) + cert.public_bytes(PEM))
        bundle.replace(server / "https.pem")


def check_layout(path):
    expected = {
        "ota": ("data", 0xe000, 0x2000),
        "ota_0": ("app", 0x10000, SLOT),
        "ota_1": ("app", 0x340000, SLOT),
    }
    with path.open(encoding="utf-8") as file:
        for row in csv.reader(file, skipinitialspace=True):
            if len(row) >= 5 and row[2] in expected:
                if (row[1], int(row[3], 0), int(row[4], 0)) != expected.pop(row[2]):
                    raise ValueError("Wrong OTA partition layout")
    if expected:
        raise ValueError("Missing OTA partitions")


def check_image(data, build):
    # ESP-IDF app descriptor follows the image and first segment headers.
    if not 320 <= len(data) <= SLOT or len(data) % 16:
        raise ValueError("Invalid app size for Neo slot")
    if (data[0] != 0xe9 or not 1 <= data[1] <= 16 or data[23] != 1 or
            struct.unpack_from("<H", data, 12)[0] != 9 or
            struct.unpack_from("<I", data, 32)[0] != 0xabcd5432):
        raise ValueError("Expected an ESP32-S3 application with a SHA-256 digest")
    if hashlib.sha256(data[:-32]).digest() != data[-32:]:
        raise ValueError("Bad ESP image digest")
    if f"neo-ota:um_feathers3neo:{build}\0".encode("ascii") not in data:
        raise ValueError("Missing Neo installer marker or wrong build")


def publish(data, build, releases, key):
    if not 1 <= build <= MAX_BUILD:
        raise ValueError("Invalid build number")
    if not isinstance(key, ec.EllipticCurvePrivateKey) or not isinstance(key.curve, ec.SECP256R1):
        raise ValueError("Use the P-256 signing key")
    check_image(data, build)
    fields = dict(v=1, board="um_feathers3neo", build=build,
                  size=len(data), sha256=hashlib.sha256(data).hexdigest())
    manifest = (json.dumps(fields, sort_keys=True, separators=(",", ":")) + "\n").encode("ascii")
    signature = key.sign(manifest, ec.ECDSA(hashes.SHA256()))
    # Stage all three files on one filesystem. Only numeric directories are served.
    with TemporaryDirectory(dir=releases) as tmp:
        folder = Path(tmp) / "staging"
        folder.mkdir(mode=0o700)
        write_private(folder / IMAGE, data)
        write_private(folder / "manifest.json", manifest)
        write_private(folder / "manifest.sig", signature)
        if any(p.name.isdecimal() and int(p.name) >= build for p in releases.iterdir()):
            raise ValueError("Build must increase and existing releases are immutable")
        folder.rename(releases / str(build))


def build_release(args, password):
    root, sketches = args.root, args.sketches
    if not 1 <= args.build <= MAX_BUILD:
        raise ValueError("Invalid build number")
    key = serialization.load_pem_private_key((root / "offline/signing.pem").read_bytes(), password)
    sketch = sketches / "FeatherS3Neo"
    if not (sketches / "HAeInk/HAeInk.ino").is_file() or not (sketch / "arduino_secrets.h").is_file():
        raise ValueError("Expected private HAeInk and FeatherS3Neo sibling sketches with secrets")
    header = (root / "ota_credentials.h").read_bytes()
    public = key.public_key().public_bytes(PEM, serialization.PublicFormat.SubjectPublicKeyInfo)
    if public not in header or (root / "server/token").read_bytes() not in header:
        raise ValueError("Signing or server identity does not match the private device header")
    if header != (sketch / "ota_credentials.h").read_bytes():
        raise ValueError("Wrong ota_credentials.h for this release root")
    cli = [args.cli]
    if args.config:
        cli.extend(["--config-file", str(args.config)])
    cores = subprocess.run(cli + ["core", "list", "--format", "json"], capture_output=True)
    if cores.returncode or not any(
        p["id"] == "esp32:esp32" and p.get("installed_version") == "3.3.11"
        for p in json.loads(cores.stdout)["platforms"]
    ):
        raise ValueError("Requires Arduino-ESP32 3.3.11")
    flags = (f"-DHA_EINK_OTA=1 -DHA_EINK_BUILD={args.build} "
             f"-DHA_EINK_UPDATE_SECONDS={args.interval}")
    with TemporaryDirectory(dir=root) as tmp:
        work, out = Path(tmp) / "build", Path(tmp) / "out"
        cmd = cli + ["compile", "--fqbn", FQBN, "--build-path", str(work),
                     "--jobs", str(args.jobs), "--output-dir", str(out), "--build-property",
                     f"compiler.cpp.extra_flags={flags}"]
        # Compiler diagnostics may include lines from private headers.
        with (root / "compile.log").open("wb") as log:
            process = subprocess.run(cmd + [str(sketch)], stdout=log, stderr=subprocess.STDOUT)
        if process.returncode:
            raise ValueError("Compilation failed. See compile.log in your private root")
        check_layout(work / "partitions.csv")
        publish((out / IMAGE).read_bytes(), args.build, root / "server/releases", key)
        if args.usb:
            usb = root / "usb"
            usb.mkdir(mode=0o700, exist_ok=True)
            out.rename(usb / str(args.build))


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass  # Never log request input.

    def do_GET(self):
        auth = self.headers.get_all("Authorization", [])
        if len(auth) != 1 or not hmac.compare_digest(auth[0].encode("latin1"), self.server.auth):
            self.send_error(401)
            return
        match = re.fullmatch(r"/([1-9][0-9]{0,9})/(manifest\.json|manifest\.sig|FeatherS3Neo\.ino\.bin)",
                             self.path)
        if not match or int(match[1]) > MAX_BUILD:
            self.send_error(404)
            return
        path = self.server.releases / match[1] / match[2]
        if not path.is_file() or path.resolve() != path:
            self.send_error(404)
            return
        with path.open("rb") as file:
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Cache-Control", "private, no-store")
            self.send_header("Content-Length", str(path.stat().st_size))
            self.end_headers()
            shutil.copyfileobj(file, self.wfile)


class Server(HTTPServer):
    def __init__(self, directory, bind, port):
        ip = ipaddress.IPv4Address(bind)
        if not any(ip in ipaddress.IPv4Network(net) for net in
                   ("127.0.0.0/8", "10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")):
            raise ValueError("Use a specific private LAN IPv4 address")
        self.releases = directory.resolve() / "releases"
        token = (directory / "token").read_bytes()
        if not re.fullmatch(rb"[A-Za-z0-9_-]{43}", token):
            raise ValueError("Invalid device token")
        self.auth = b"Bearer " + token
        self.tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.tls.minimum_version = ssl.TLSVersion.TLSv1_2
        self.tls.load_cert_chain(directory / "https.pem")
        super().__init__((str(ip), port), Handler)

    def get_request(self):
        client, peer = super().get_request()
        client.settimeout(10)
        return self.tls.wrap_socket(client, server_side=True), peer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    init = commands.add_parser("init", help="Create private keys and a device header")
    init.add_argument("--host", required=True, help="LAN DNS name visible to the Neo")
    init.add_argument("--port", type=int, default=8443)
    renew_cmd = commands.add_parser("renew", help="Renew the HTTPS server certificate")
    build = commands.add_parser("build", help="Compile, validate and sign one release")
    for sub in (init, renew_cmd, build):
        sub.add_argument("--root", type=private, required=True)
    build.add_argument("--sketches", type=private, required=True)
    build.add_argument("--build", type=int, required=True)
    build.add_argument("--interval", type=int, choices=(60, 900), default=60)
    build.add_argument("--cli", default="arduino-cli")
    build.add_argument("--config", type=Path)
    build.add_argument("--jobs", type=int, default=0, help="Parallel compiler jobs (0 uses all cores)")
    build.add_argument("--usb", action="store_true", help="Also keep a private Arduino upload directory")
    serve = commands.add_parser("serve", help="Temporarily serve a private release directory")
    serve.add_argument("--server", type=private, required=True)
    serve.add_argument("--bind", required=True, help="Local private IPv4 address")
    args = parser.parse_args()
    if args.action == "serve":
        port = int((args.server / "port").read_text("ascii"))
        with Server(args.server, args.bind, port) as listener:
            print(f"Serving Neo releases on {args.bind}:{port}. Press Ctrl+C to stop.")
            listener.serve_forever()
        return
    password = getpass.getpass("Offline key passphrase: ").encode()
    if args.action == "init":
        if password != getpass.getpass("Repeat passphrase: ").encode():
            raise ValueError("Passphrases did not match")
        initialize(args.root, args.host, args.port, password)
        print("Created the private device header and key directories.")
    elif args.action == "renew":
        renew(args.root, password)
        print("Renewed the HTTPS certificate. Restart the server.")
    else:
        build_release(args, password)
        print(f"Signed Neo build {args.build}.")


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
    except (OSError, ValueError) as error:
        raise SystemExit(str(error))
