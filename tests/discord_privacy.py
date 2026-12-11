"""Headless regression coverage for Discord blacklist privacy and persistence."""
from pathlib import Path
import json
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
    host = BUILD / "discord-privacy-test.exe"
    libraries = "gdi32 comctl32 shell32 ole32 oleaut32 uuid winmm dwmapi uxtheme urlmon mfplat mfreadwrite mfplay mfuuid propsys msimg32 advapi32 comdlg32 ws2_32 iphlpapi bcrypt".split()
    subprocess.run([compiler, "tests/discord_privacy_host.c",
                    "components/CharterGAPI/src/charter_gapi.c", "components/CharterGAPI/src/charter_gapi_core.c",
                    "-Isrc", "-Iresources", "-Icomponents/CharterGAPI/include", "-O2", "-std=c11", "-municode",
                    *["-l" + library for library in libraries], "-o", str(host)],
                   check=True, cwd=ROOT, env=environment)
    with tempfile.TemporaryDirectory(prefix="discord-privacy-", dir=BUILD) as temporary:
        config = Path(temporary) / "discord.cfg"
        result = subprocess.run([str(host), str(config)], env=environment, check=True,
                                capture_output=True, text=True)
        activities = [json.loads(line)["args"]["activity"] for line in result.stdout.splitlines()
                      if line.startswith("{")]
        assert len(activities) == 3
        for activity in activities:
            assert activity["type"] == 2
            assert activity["details"] == "Listening to blacklisted song"
            assert set(activity) == {"type", "details", "state", "instance"}
            assert activity["state"] in {"Charter Media Player", "Paused"}
        assert activities[-1]["state"] == "Paused"
        print(result.stdout.splitlines()[-1])
        preferences = config.read_text(encoding="utf-16")
        assert "hide_blacklisted=0" in preferences
        assert "enabled=0" in preferences


if __name__ == "__main__":
    main()
