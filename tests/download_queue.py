"""Stress the production download queue using short-lived local child processes."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build-stage"


def main():
    BUILD.mkdir(exist_ok=True)
    compiler = shutil.which("gcc") or r"C:\msys64\ucrt64\bin\gcc.exe"
    environment = dict(os.environ)
    environment["PATH"] = str(Path(compiler).parent) + os.pathsep + environment["PATH"]
    fixture = BUILD / "queue-downloader-fixture.exe"
    subprocess.run([compiler, "tests/queue_downloader_fixture.c", "-O2", "-std=c11", "-Wall",
                    "-Wextra", "-Wpedantic", "-municode", "-o", str(fixture)],
                   check=True, cwd=ROOT, env=environment)
    host = BUILD / "download-queue-test.exe"
    libraries = "gdi32 comctl32 shell32 ole32 oleaut32 uuid winmm dwmapi uxtheme urlmon mfplat mfreadwrite mfplay mfuuid propsys msimg32 advapi32 comdlg32 ws2_32 iphlpapi bcrypt".split()
    subprocess.run([compiler, "tests/download_queue_host.c",
                    "components/CharterGAPI/src/charter_gapi.c", "components/CharterGAPI/src/charter_gapi_core.c",
                    "-Isrc", "-Iresources", "-Icomponents/CharterGAPI/include", "-O2", "-std=c11",
                    "-Wall", "-Wextra", "-Wpedantic", "-municode",
                    *["-l" + library for library in libraries], "-o", str(host)],
                   check=True, cwd=ROOT, env=environment)
    with tempfile.TemporaryDirectory(prefix="download-queue-", dir=BUILD) as temporary:
        subprocess.run([str(host), str(fixture), str(Path(temporary).resolve())],
                       env=environment, check=True, timeout=45)


if __name__ == "__main__":
    main()
