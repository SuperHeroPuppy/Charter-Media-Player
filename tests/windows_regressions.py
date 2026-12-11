"""Hidden controls, memory rendering and a fake Discord pipe; no real app or audio."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build-stage"


def main():
    BUILD.mkdir(exist_ok=True)
    compiler = shutil.which("gcc") or r"C:\msys64\ucrt64\bin\gcc.exe"
    environment = dict(os.environ)
    environment["PATH"] = str(Path(compiler).parent) + os.pathsep + environment["PATH"]
    libraries = "gdi32 comctl32 shell32 ole32 oleaut32 uuid winmm dwmapi uxtheme urlmon mfplat mfreadwrite mfplay mfuuid propsys msimg32 advapi32 comdlg32 ws2_32 iphlpapi bcrypt".split()
    with tempfile.TemporaryDirectory(prefix="windows-regressions-", dir=BUILD) as temporary:
        with wave.open(str(Path(temporary) / "duration.wav"), "wb") as fixture:
            fixture.setparams((1, 2, 8000, 0, "NONE", "not compressed"))
            fixture.writeframes(bytes(8000 * 2 * 2))
        resources = Path(temporary) / "resources.o"
        windres = Path(compiler).parent / "windres.exe"
        subprocess.run([str(windres), "resources/CharterMediaPlayer.rc", "-Iresources",
                        "-O", "coff", "-o", str(resources)], check=True, cwd=ROOT, env=environment)
        for name in ("discord_presence", "library_playback"):
            host = BUILD / (name.replace("_", "-") + "-test.exe")
            subprocess.run([compiler, "tests/" + name + "_host.c",
                            "components/CharterGAPI/src/charter_gapi.c",
                            "components/CharterGAPI/src/charter_gapi_core.c",
                            str(resources),
                            "-Isrc", "-Iresources", "-Icomponents/CharterGAPI/include",
                            "-O2", "-std=c11", "-Wall", "-Wextra", "-Wpedantic", "-municode",
                            *["-l" + library for library in libraries], "-o", str(host)],
                           check=True, cwd=ROOT, env=environment)
            subprocess.run([str(host), str(Path(temporary).resolve())],
                           check=True, env=environment, timeout=30)


if __name__ == "__main__":
    main()
