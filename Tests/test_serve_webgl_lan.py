#!/usr/bin/env python3
from __future__ import annotations

import http.client
import importlib.util
import ipaddress
import shutil
import ssl
import tempfile
import threading
import unittest
from functools import partial
from http.server import ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("serve_webgl_lan", ROOT / "Tools/serve_webgl_lan.py")
assert SPEC is not None and SPEC.loader is not None
serve = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(serve)


class QuietHandler(serve.NoCacheHandler):
    def log_message(self, _format: str, *args: object) -> None:
        pass


class ServeWebGllanTests(unittest.TestCase):
    def test_certificate_san_accepts_ip_and_dns(self) -> None:
        self.assertEqual(serve.certificate_san("192.168.1.24"), "IP:192.168.1.24")
        self.assertEqual(serve.certificate_san("game.lan"), "DNS:game.lan")
        with self.assertRaises(ValueError):
            serve.certificate_san("bad,name")

    def test_generated_certificate_and_https_static_response(self) -> None:
        openssl = shutil.which("openssl")
        if openssl is None:
            self.skipTest("OpenSSL is not installed")
        with tempfile.TemporaryDirectory() as temp_name:
            temp = Path(temp_name)
            build = temp / "build"
            build.mkdir()
            (build / "kimia_webgl.html").write_text("<!doctype html><h1>KIMIA LAN</h1>", encoding="utf-8")
            (build / "webrtc-peer.js").write_text("window.KimiaPeer = {};", encoding="utf-8")
            cert = temp / "localhost.crt.pem"
            key = temp / "localhost.key.pem"
            serve.generate_certificate(openssl, cert, key, "127.0.0.1")
            decoded = ssl._ssl._test_decode_cert(str(cert))
            sans = {value for _, value in decoded["subjectAltName"]}
            self.assertIn("127.0.0.1", sans)
            self.assertIn("localhost", sans)

            tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            tls.load_cert_chain(str(cert), str(key))
            server = ThreadingHTTPServer(("127.0.0.1", 0), partial(QuietHandler, directory=str(build)))
            server.daemon_threads = True
            server.socket = tls.wrap_socket(server.socket, server_side=True)
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            client_context = ssl._create_unverified_context()
            try:
                connection = http.client.HTTPSConnection(
                    "127.0.0.1", server.server_address[1], context=client_context, timeout=5
                )
                connection.request("GET", "/kimia_webgl.html")
                response = connection.getresponse()
                body = response.read().decode("utf-8")
                self.assertEqual(response.status, 200)
                self.assertIn("KIMIA LAN", body)
                self.assertEqual(response.getheader("Cache-Control"), "no-store")
                connection.close()
            finally:
                server.shutdown()
                server.server_close()
                thread.join(timeout=5)

    def test_discovery_falls_back_to_loopback(self) -> None:
        address = serve.discover_local_ipv4()
        self.assertIsInstance(ipaddress.ip_address(address), ipaddress.IPv4Address)


if __name__ == "__main__":
    unittest.main()
