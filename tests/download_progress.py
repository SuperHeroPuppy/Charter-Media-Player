"""Exercise the bundled downloader against a localhost-only media fixture."""
from pathlib import Path
import ctypes
import functools
import http.server
import json
import os
import shutil
import subprocess
import tempfile
import threading
import wave

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build-stage"


def windows_arguments(command):
    shell = ctypes.windll.shell32
    shell.CommandLineToArgvW.argtypes = (ctypes.c_wchar_p, ctypes.POINTER(ctypes.c_int))
    shell.CommandLineToArgvW.restype = ctypes.POINTER(ctypes.c_wchar_p)
    count = ctypes.c_int()
    arguments = shell.CommandLineToArgvW("yt-dlp.exe " + command, ctypes.byref(count))
    try:
        return list(arguments[:count.value])[1:]
    finally:
        ctypes.windll.kernel32.LocalFree.argtypes = (ctypes.c_void_p,)
        ctypes.windll.kernel32.LocalFree(arguments)


class QuietHandler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def main():
    BUILD.mkdir(exist_ok=True)
    compiler = shutil.which("gcc") or r"C:\msys64\ucrt64\bin\gcc.exe"
    environment = dict(os.environ)
    environment["PATH"] = str(Path(compiler).parent) + os.pathsep + environment["PATH"]
    host = BUILD / "download-progress-test.exe"
    libraries = "gdi32 comctl32 shell32 ole32 oleaut32 uuid winmm dwmapi uxtheme urlmon mfplat mfreadwrite mfplay mfuuid propsys msimg32 advapi32 comdlg32 ws2_32 iphlpapi bcrypt".split()
    subprocess.run([compiler, "tests/download_progress_host.c",
                    "components/CharterGAPI/src/charter_gapi.c", "components/CharterGAPI/src/charter_gapi_core.c",
                    "-Isrc", "-Iresources", "-Icomponents/CharterGAPI/include", "-O2", "-std=c11",
                    "-Wall", "-Wextra", "-Wpedantic", "-municode",
                    *["-l" + library for library in libraries], "-o", str(host)],
                   check=True, cwd=ROOT, env=environment)
    downloader = Path(os.environ["LOCALAPPDATA"]) / "Charter Media Player" / "Tools" / "yt-dlp.exe"
    if not downloader.is_file():
        downloader = Path(shutil.which("yt-dlp.exe") or "")
    assert downloader.is_file(), "Install Charter's download support before running this test."
    command = subprocess.check_output([str(host), "--args"], env=environment).decode("utf-8")
    arguments = windows_arguments(command)
    with tempfile.TemporaryDirectory(prefix="download-progress-", dir=BUILD) as temporary:
        directory = Path(temporary).resolve()
        with wave.open(str(directory / "fixture.wav"), "wb") as audio:
            audio.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
            audio.writeframes(b"\0\0" * 480000)
        handler = functools.partial(QuietHandler, directory=str(directory))
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            url = f"http://127.0.0.1:{server.server_port}/fixture.wav"
            entry = {"title": 'Fixture 日本 "song"\tline\nnext', "ext": "wav",
                     "extractor": "generic", "webpage_url": url, "url": url,
                     "formats": [{"format_id": "audio", "ext": "wav", "url": url,
                                  "filesize": (directory / "fixture.wav").stat().st_size}]}
            metadata = {"_type": "playlist", "id": "fixture-list", "title": "Fixture playlist",
                        "extractor": "generic", "extractor_key": "Generic", "webpage_url": url,
                        "entries": [dict(entry, id=f"fixture-{i}") for i in range(1, 4)]}
            info = directory / "fixture.info.json"
            info.write_text(json.dumps(metadata), encoding="utf-8")
            discovery = subprocess.check_output([str(host), "--playlist-args"], env=environment).decode("utf-8")
            listing = subprocess.run([str(downloader), "--ignore-config", "--no-cache-dir",
                                      "--no-clean-info-json", "--newline", "--no-color", "--encoding", "utf-8",
                                      *windows_arguments(discovery), "--load-info-json", str(info)],
                                     stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30, check=True)
            entries = [line.split("\t") for line in listing.stdout.decode("utf-8").splitlines()
                       if line.startswith("__CHARTER_ENTRY__\t")]
            assert len(entries) == 3
            for index, entry in enumerate(entries, 1):
                assert len(entry) == 6 and int(entry[1]) == index and int(entry[2]) == 3
                assert json.loads(entry[-1]).startswith("Fixture 日本")
            assert not list(directory.glob("received-*.wav")), "Playlist expansion must not download media."
            result = subprocess.run([str(downloader), "--ignore-config", "--no-cache-dir",
                                     "--no-clean-info-json",
                                     "--newline", "--no-color", "--encoding", "utf-8", *arguments,
                                     "--load-info-json", str(info), "-o", str(directory / "received-%(playlist_index)s.wav")],
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
            if result.returncode:
                print(ascii(result.stdout.decode("utf-8", errors="replace")[-8000:]))
                result.check_returncode()
            records = directory / "records.txt"
            records.write_bytes(result.stdout)
            for index in range(1, 4):
                assert (directory / f"received-{index}.wav").read_bytes() == (directory / "fixture.wav").read_bytes()
            try:
                subprocess.run([str(host), str(records)], env=environment, check=True, timeout=15)
            except subprocess.CalledProcessError:
                print(ascii(result.stdout.decode("utf-8", errors="replace")[-8000:]))
                raise
        finally:
            server.shutdown()
            server.server_close()
            thread.join(timeout=5)


if __name__ == "__main__":
    main()
