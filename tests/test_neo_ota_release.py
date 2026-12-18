"""Run with py -3.14 -B tests/test_neo_ota_release.py. No device or private files needed."""

import hashlib
import http.client
import pathlib
import socket
import ssl
import struct
import sys
import tempfile
import threading
import unittest
from types import SimpleNamespace
from unittest.mock import patch

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[1] / "tools"))
import neo_ota as ota


def fake_image(build, chip=9, descriptor=0xabcd5432):
    data = bytearray(1024)
    data[0], data[1], data[23] = 0xe9, 1, 1
    struct.pack_into("<H", data, 12, chip)
    struct.pack_into("<III", data, 24, 0x3c000020, 976, descriptor)
    marker = f"neo-ota:um_feathers3neo:{build}\0".encode("ascii")
    data[300:300 + len(marker)] = marker
    data[-1] = 0xef
    for byte in data[32:1008]:
        data[-1] ^= byte
    return bytes(data) + hashlib.sha256(data).digest()


LAYOUT = """# Name, Type, SubType, Offset, Size, Flags
otadata, data, ota, 0xe000, 0x2000,
app0, app, ota_0, 0x10000, 0x330000,
app1, app, ota_1, 0x340000, 0x330000,
"""


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = pathlib.Path(self.temp.name) / "test"
        self.root.mkdir()
        self.key = ec.generate_private_key(ec.SECP256R1())

    def test_reject_broken_and_wrong_target_images(self):
        valid = fake_image(42)
        for image in (b"", valid[:-1], valid[:-1] + bytes([valid[-1] ^ 1]),
                      valid + bytes(ota.SLOT), fake_image(420), fake_image(42, chip=0),
                      fake_image(42, descriptor=0)):
            with self.assertRaises(ValueError):
                ota.publish(image, 42, self.root, self.key)
        with self.assertRaises(ValueError):
            ota.publish(valid, 42, self.root, ec.generate_private_key(ec.SECP384R1()))
        for build in (0, -1, ota.MAX_BUILD + 1):
            with self.assertRaises(ValueError):
                ota.publish(fake_image(build), build, self.root, self.key)
        self.assertFalse(list(self.root.iterdir()))

    def test_monotonic_and_signed_exact_bytes(self):
        original = fake_image(42)
        ota.publish(original, 42, self.root, self.key)
        folder = self.root / "42"
        sig = (folder / "manifest.sig").read_bytes()
        doc = (folder / "manifest.json").read_bytes()
        digest = hashlib.sha256(original).hexdigest()
        self.assertEqual(doc, ('{"board":"um_feathers3neo","build":42,"sha256":"' +
                               digest + '","size":1056,"v":1}\n').encode("ascii"))
        self.assertLessEqual(len(sig), 72)
        self.key.public_key().verify(sig, doc, ec.ECDSA(hashes.SHA256()))
        with self.assertRaises(InvalidSignature):
            self.key.public_key().verify(sig, doc.rstrip(), ec.ECDSA(hashes.SHA256()))
        for build in (42, 41):
            with self.assertRaises(ValueError):
                ota.publish(fake_image(build), build, self.root, self.key)
        self.assertEqual(sig, (folder / "manifest.sig").read_bytes())
        ota.publish(fake_image(43), 43, self.root, self.key)
        self.assertEqual(original, (folder / ota.IMAGE).read_bytes())

    def test_private_build_and_layout(self):
        root, sketches = self.root / "ota", self.root / "sketches"
        ota.initialize(root, "ota.example", 8443, b"test")
        (sketches / "HAeInk").mkdir(parents=True)
        (sketches / "HAeInk/HAeInk.ino").touch()
        neo = sketches / "FeatherS3Neo"
        neo.mkdir()
        (neo / "arduino_secrets.h").touch()
        (neo / "ota_credentials.h").write_bytes((root / "ota_credentials.h").read_bytes())
        args = SimpleNamespace(root=root, build=17, sketches=sketches, cli="arduino-cli",
                               config=None, interval=900, usb=True, jobs=1)

        def compile_sketch(command, **kwargs):
            if command[1] == "core":
                return SimpleNamespace(
                    returncode=0,
                    stdout=b'{"platforms":[{"id":"esp32:esp32","installed_version":"3.3.11"}]}')
            self.assertEqual(command[command.index("--fqbn") + 1], ota.FQBN)
            flags = command[command.index("--build-property") + 1]
            self.assertIn("-DHA_EINK_BUILD=17", flags)
            self.assertIn("-DHA_EINK_OTA=1", flags)
            self.assertIn("-DHA_EINK_UPDATE_SECONDS=900", flags)
            work = pathlib.Path(command[command.index("--build-path") + 1])
            out = pathlib.Path(command[command.index("--output-dir") + 1])
            work.mkdir()
            out.mkdir()
            (out / ota.IMAGE).write_bytes(fake_image(17))
            (work / "partitions.csv").write_text(LAYOUT)
            return SimpleNamespace(returncode=0)

        with patch.object(ota.subprocess, "run", side_effect=compile_sketch):
            ota.build_release(args, b"test")
        self.assertEqual((root / "usb/17" / ota.IMAGE).read_bytes(), fake_image(17))
        self.assertEqual((root / "server/releases/17" / ota.IMAGE).read_bytes(), fake_image(17))
        path = root / "invalid.csv"
        for csv in (LAYOUT.replace("0x330000", "0x10000"), LAYOUT.replace("ota_1", "spiffs")):
            path.write_text(csv)
            with self.assertRaises(ValueError):
                ota.check_layout(path)
        with self.assertRaises(ValueError):
            ota.private(pathlib.Path(__file__).resolve().parent)

    def test_temporary_lan_server(self):
        root = self.root / "profile"
        with self.assertRaises(ValueError):
            ota.initialize(root, "host/path", 8443, b"test")
        ota.initialize(root, "localhost", 8443, b"test")
        with self.assertRaises(FileExistsError):
            ota.initialize(root, "localhost", 8443, b"test")
        header = (root / "ota_credentials.h").read_bytes()
        self.assertNotIn(b"PRIVATE KEY", header)
        self.assertIn(b"https://localhost:8443", header)
        directory = root / "server"
        token = (directory / "token").read_text()
        self.assertIn(token.encode("ascii"), header)
        ota.renew(root, b"test")
        self.assertEqual(header, (root / "ota_credentials.h").read_bytes())
        key = serialization.load_pem_private_key((root / "offline/signing.pem").read_bytes(), b"test")
        public = key.public_key().public_bytes(ota.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)
        self.assertIn(public, header)
        ota.publish(fake_image(5), 5, directory / "releases", key)
        context = ssl.create_default_context(cafile=str(root / "offline/ca.pem"))
        with self.assertRaises(ValueError):
            ota.Server(directory, "0.0.0.0", 0)
        with ota.Server(directory, "127.0.0.1", 0) as server:
            worker = threading.Thread(target=server.serve_forever, daemon=True)
            worker.start()
            try:
                def fetch(path, code, auth=token):
                    conn = http.client.HTTPSConnection("localhost", server.server_port,
                                                       context=context, timeout=5)
                    try:
                        headers = {"Authorization": "Bearer " + auth} if auth else {}
                        # Keep TLS hostname verification and skip the Windows IPv6 fallback delay.
                        address = (socket.AF_INET, socket.SOCK_STREAM, 6, "",
                                   ("127.0.0.1", server.server_port))
                        with patch("socket.getaddrinfo", return_value=[address]):
                            conn.request("GET", path, headers=headers)
                        reply = conn.getresponse()
                        self.assertEqual(reply.status, code)
                        content = reply.read()
                        self.assertEqual(len(content), int(reply.headers["Content-Length"]))
                        return content
                    finally:
                        conn.close()

                fetch("/5/manifest.json", 401, auth="")
                fetch("/5/manifest.json", 401, auth="wrong")
                for path in ("/", "/token", "/5/../../token", "/5/%2e%2e/token",
                             "/5/manifest.json?token=something", "/05/manifest.json",
                             "/123/manifest.sig", "/5/FeatherS3Neo.ino.merged.bin"):
                    fetch(path, 404)
                for name in ("manifest.json", "manifest.sig", ota.IMAGE):
                    self.assertEqual(fetch("/5/" + name, 200),
                                     (directory / "releases/5" / name).read_bytes())
            finally:
                server.shutdown()
                worker.join(5)


if __name__ == "__main__":
    unittest.main()
