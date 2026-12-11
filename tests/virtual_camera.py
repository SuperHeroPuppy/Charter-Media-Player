"""Open the real DirectShow filter and check live I420 frames and shutdown.

Run with the Windows camera DLL built and ffmpeg.exe available on PATH or pass
the path to ffmpeg as the first argument. Refuses to touch an installed camera.
"""
import ctypes
import mmap
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import threading
import time
import winreg


ROOT = Path(__file__).resolve().parents[1]
NAME = "Charter Streamer Camera"
CLSID = "{E63FE79F-F400-4120-B2D1-E282BB60418B}"
CLASS_KEY = "Software\\Classes\\CLSID\\" + CLSID
DEVICE_KEY = (
    "Software\\Classes\\CLSID\\{860BB310-5D01-11D0-BD3B-00A0C911CE86}\\Instance\\" + CLSID
)
PIXELS = 640 * 360
FRAME = PIXELS * 3 // 2
MAPPING = "Local\\CharterStreamerCameraFrames-I420"


def present(key):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, key):
            return True
    except FileNotFoundError:
        return False


def main():
    if present(CLASS_KEY) or present(DEVICE_KEY):
        raise SystemExit("The camera is registered. Disable it before running this test.")
    ffmpeg = sys.argv[1] if len(sys.argv) > 1 else shutil.which("ffmpeg")
    if not ffmpeg:
        raise SystemExit("Pass the path to ffmpeg.exe to run the DirectShow test.")
    library = ctypes.WinDLL(str(ROOT / ".build-stage" / "CharterStreamerCamera.dll"))
    tick = ctypes.windll.kernel32.GetTickCount
    tick.restype = ctypes.c_uint32
    flags = {"creationflags": subprocess.CREATE_NO_WINDOW} if hasattr(subprocess, "CREATE_NO_WINDOW") else {}
    try:
        assert library.DllRegisterServer() == 0
        assert present(CLASS_KEY) and present(DEVICE_KEY)
        with mmap.mmap(-1, FRAME + 12, tagname=MAPPING) as feed:
            def publish(sequence, luma, active):
                feed[:12] = struct.pack("<iiI", sequence - 1, active, tick())
                feed[12:] = bytes([luma]) * PIXELS + bytes([128]) * (FRAME - PIXELS)
                feed[:4] = struct.pack("<i", sequence)

            publish(2, 93, 1)

            def change_feed():
                time.sleep(0.65)
                publish(4, 173, 1)
                time.sleep(0.65)
                publish(6, 173, 0)

            writer = threading.Thread(target=change_feed)
            writer.start()
            try:
                result = subprocess.run(
                    [ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error",
                     "-f", "dshow", "-pixel_format", "yuv420p", "-framerate", "30",
                     "-video_size", "640x360", "-i", "video=" + NAME,
                     "-frames:v", "64", "-c:v", "rawvideo", "-pix_fmt", "yuv420p",
                     "-f", "rawvideo", "pipe:1"],
                    capture_output=True, timeout=12, check=False, **flags)
            finally:
                writer.join()
            if result.returncode:
                raise RuntimeError(result.stderr.decode(errors="replace"))
            assert len(result.stdout) == 64 * FRAME
            samples = result.stdout[0::FRAME]
            assert 93 in samples and 173 in samples and samples[-1] == 16, set(samples)
    finally:
        assert library.DllUnregisterServer() == 0
        assert not present(CLASS_KEY) and not present(DEVICE_KEY)
    print("Passed: DirectShow camera enumeration, negotiated I420, live frame changes, black output after stop, and camera removal.")


if __name__ == "__main__":
    main()
