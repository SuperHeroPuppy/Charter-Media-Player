"""Offline codec, original-byte restore, and Discord privacy regressions. No app UI."""
from pathlib import Path
import json
import os
import shutil
import struct
import subprocess
import tempfile
import wave

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build"


def main():
    BUILD.mkdir(exist_ok=True)
    compiler = shutil.which("gcc") or r"C:\msys64\ucrt64\bin\gcc.exe"
    environment = dict(os.environ)
    environment["PATH"] = str(Path(compiler).parent) + os.pathsep + environment["PATH"]
    host = BUILD / "easyshare-test.exe"
    libraries = "gdi32 comctl32 shell32 ole32 oleaut32 uuid winmm dwmapi uxtheme urlmon mfplat mfreadwrite mfplay mfuuid propsys msimg32 advapi32 comdlg32 ws2_32 iphlpapi bcrypt cabinet".split()
    subprocess.run([compiler, "tests/easyshare_host.c", "src/easyshare_codec.c",
                    "components/CharterGAPI/src/charter_gapi.c", "components/CharterGAPI/src/charter_gapi_core.c",
                    "-Isrc", "-Iresources", "-Icomponents/CharterGAPI/include", "-O2", "-std=c11", "-municode",
                    *["-l" + library for library in libraries], "-o", str(host)],
                   check=True, cwd=ROOT, env=environment)
    tool = BUILD / "EasyShareTool.exe"

    def run(executable, *arguments, good=True):
        result = subprocess.run([str(executable), *map(str, arguments)], env=environment,
                                capture_output=True, text=True, encoding="utf-8", errors="replace")
        if good and result.returncode:
            raise AssertionError(result.stdout + result.stderr)
        if not good and not result.returncode:
            raise AssertionError("Invalid input was accepted")
        return result.stdout.strip()

    with tempfile.TemporaryDirectory(prefix="easyshare-", dir=BUILD) as temporary:
        directory = Path(temporary).resolve()
        source = directory / "song.wav"
        with wave.open(str(source), "wb") as audio:
            audio.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
            audio.writeframes(b"\x11\x22\x33\x44" * 600000)
        original = source.read_bytes()
        source.with_suffix(".info.json").write_text(json.dumps({"description": "fixture " * 12000,
            "webpage_url": "https://www.youtube.com/watch?v=dQw4w9WgXcQ"}), encoding="utf-8")
        code = run(host, "--encode", "https://www.youtube.com/watch?v=dQw4w9WgXcQ",
                   "Order", "Heaven Pierce Her", "ogg")
        assert code.startswith("ES1-") and len(code) < 100
        decoded = run(tool, "--decode", code)
        assert "Title: Order" in decoded and "Format: ogg" in decoded
        link = "https://github.com/SuperHeroPuppy/Charter-Media-Player/blob/main/docs/EASYSHARE.md#code=" + code
        assert run(tool, "--decode", link) == decoded
        run(tool, "--decode", code[:-3] + "AAA", good=False)
        unicode_title, unicode_artist = "雪の歌 🎵", "音楽家"
        unicode_code = run(host, "--encode", "https://example.com/media/song", unicode_title, unicode_artist, "flac")
        assert unicode_title in run(tool, "--decode", unicode_code)
        compressed = run(host, "--encode", "https://example.com/media/" + "repeat/" * 100,
                         "a long title " * 100, "an artist " * 100, "mp3")
        assert len(compressed) < 500
        run(tool, "--decode", compressed)
        source_code = run(host, "--source", source)
        assert "Shared song" in run(tool, "--decode", source_code)
        print(run(host, "--privacy", source))

        package = directory / "song.cshare"
        file_code = run(tool, "--pack", source, package, unicode_title, unicode_artist)
        assert file_code.startswith("ESF1-") and len(file_code) == 21
        target = directory / "received"
        run(tool, "--unpack", package, target, file_code)
        restored = list(target.glob("*.wav"))
        assert len(restored) == 1 and restored[0].read_bytes() == original
        assert run(host, "--metadata", restored[0]).splitlines() == [unicode_title, unicode_artist]
        run(tool, "--unpack", package, target, file_code)
        assert len(list(target.glob("*.wav"))) == 2
        assert restored[0].read_bytes() == original

        covered = directory / "covered.cshare"
        artwork = directory / "cover.png"
        icon = (ROOT / "assets/CharterMediaPlayer.ico").read_bytes()
        images = []
        for i in range(struct.unpack_from("<H", icon, 4)[0]):
            size, offset = struct.unpack_from("<II", icon, 6 + 16 * i + 8)
            image = icon[offset:offset + size]
            if image.startswith(b"\x89PNG\r\n\x1a\n"):
                images.append(image)
        assert images, "The shipped Charter icon must contain its PNG artwork"
        artwork.write_bytes(max(images, key=len))
        cover_code = run(host, "--cover", source, artwork, covered)
        cover_target = directory / "cover-received"
        run(tool, "--unpack", covered, cover_target, cover_code)
        assert next(cover_target.glob("*.easyshare-cover.png")).read_bytes() == artwork.read_bytes()

        wrong = file_code[:-1] + ("A" if file_code[-1] != "A" else "B")
        run(tool, "--unpack", package, directory / "wrong", wrong, good=False)
        damaged = directory / "damaged.cshare"
        payload = bytearray(package.read_bytes()); payload[-1] ^= 1; damaged.write_bytes(payload)
        bad_target = directory / "bad"
        run(tool, "--unpack", damaged, bad_target, good=False)
        assert not list(bad_target.glob("*"))
        damaged.write_bytes(package.read_bytes()[:-1])
        run(tool, "--unpack", damaged, directory / "truncated", good=False)
        payload = bytearray(package.read_bytes()); payload[8:12] = b"\xff" * 4; damaged.write_bytes(payload)
        run(tool, "--unpack", damaged, directory / "bad-header", good=False)
        traversal = directory / "traversal.cshare"
        run(tool, "--pack", source, traversal, "../../outside", "Charter")
        run(tool, "--unpack", traversal, directory / "safe")
        assert len(list((directory / "safe").glob("*.wav"))) == 1
        print(run(host, "--cancel", source, directory / "cancelled.cshare", package, directory / "cancelled"))
        assert not (directory / "cancelled.cshare").exists()
        assert not list((directory / "cancelled").glob("*"))
        assert not list(directory.rglob("*.partial"))
        (directory / "download.wav").write_bytes(original)
        print(run(host, "--download-result", directory, code))
        print(run(host, "--fuzz", directory))
        print(f"Passed: {len(code)}-character source code; 21-character file code; Unicode/compressed links; original bytes/metadata/artwork; collision, corruption, traversal, and cancellation checks.")


if __name__ == "__main__":
    main()
