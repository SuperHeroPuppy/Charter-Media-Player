"""Local wire-protocol regression tests; no application windows or real library."""
from pathlib import Path
import json
import os
import shutil
import socket
import struct
import subprocess
import tempfile
import time
import zlib

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build-stage"
HOST = BUILD / "sync-protocol-test.exe"
MAGIC = b"CHARTER_SYNC_1\n"


def read_exact(connection, length):
    result = bytearray()
    while len(result) < length:
        chunk = connection.recv(length - len(result))
        if not chunk:
            raise AssertionError("Unexpected disconnect")
        result.extend(chunk)
    return bytes(result)


def check_session(directory, payload, mode):
    code_file = directory / (mode + ".code")
    process = subprocess.Popen([str(HOST), str(directory / "sample.m4a"), str(code_file), mode])
    try:
        deadline = time.monotonic() + 5
        while not code_file.exists() and time.monotonic() < deadline:
            if process.poll() is not None:
                raise AssertionError("Transfer host could not start")
            time.sleep(0.02)
        code = code_file.read_bytes()
        assert len(code) == 6 and code.isdigit()
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as discovery:
            discovery.settimeout(0.15)
            discovery.sendto(b"CHARTER_DISCOVER_1 invalid\n", ("127.0.0.1", 43752))
            try:
                discovery.recv(512)
                raise AssertionError("Malformed discovery request was accepted")
            except socket.timeout:
                pass
            nonce = b"d" * 32
            discovery.sendto(b"CHARTER_DISCOVER_1 " + nonce + b"\n", ("127.0.0.1", 43752))
            discovery.settimeout(2)
            fields = discovery.recv(512).strip().split(b" ", 3)
            assert fields[:3] == [b"CHARTER_HERE_1", nonce, b"43751"]
            assert len(fields) == 4  # No pairing secret is in discovery.
        with socket.create_connection(("127.0.0.1", 43751), timeout=4) as connection:
            assert read_exact(connection, len(MAGIC)) == MAGIC
            if mode == "cancel":
                assert connection.recv(1) == b""
            elif mode == "wrong":
                connection.sendall(b"000000")
                assert read_exact(connection, 2) == b"NO"
                assert connection.recv(1) == b""
            else:
                for offset in range(0, 6, 2):
                    connection.sendall(code[offset:offset + 2])
                    time.sleep(0.03)
                assert read_exact(connection, 2) == b"OK"
                assert struct.unpack("!I", read_exact(connection, 4))[0] == 1
                length = struct.unpack("!I", read_exact(connection, 4))[0]
                metadata = json.loads(read_exact(connection, length))
                assert metadata["title"] == "Pairing test" and metadata["artist"] == "Charter"
                assert metadata["liked"] and metadata["starred"]
                assert read_exact(connection, metadata["size"]) == payload
                assert struct.unpack("!I", read_exact(connection, 4))[0] == zlib.crc32(payload)
                connection.sendall(b"K")
        assert process.wait(timeout=5) == 0
    finally:
        if process.poll() is None:
            process.kill()
            process.wait()


def main():
    BUILD.mkdir(exist_ok=True)
    compiler = shutil.which("gcc") or r"C:\msys64\ucrt64\bin\gcc.exe"
    environment = dict(os.environ)
    environment["PATH"] = str(Path(compiler).parent) + os.pathsep + environment["PATH"]
    subprocess.run([compiler, str(ROOT / "tests/sync_protocol_host.c"),
                    "-I" + str(ROOT / "components/CharterGAPI/include"),
                    "-O2", "-std=c11", "-municode", "-lws2_32", "-lbcrypt", "-luser32",
                    "-o", str(HOST)], check=True, env=environment)
    with tempfile.TemporaryDirectory(prefix="sync-protocol-", dir=BUILD) as temporary:
        directory = Path(temporary).resolve()
        assert directory.is_relative_to(BUILD.resolve())
        payload = b"Charter pairing regression fixture\x00\xff" * 4096
        (directory / "sample.m4a").write_bytes(payload)
        for mode in ("success", "wrong", "cancel"):
            check_session(directory, payload, mode)
    print("Passed: discovery, fragmented pairing, file checksum, wrong-code rejection, cancellation.")


if __name__ == "__main__":
    main()
