"""Exercise the real installer against a temporary install and separate registry keys."""
import ctypes
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import uuid
import winreg


ROOT = Path(__file__).resolve().parents[1]
STAGE = ROOT / ".build-stage"
PROGRAM = "CharterMediaPlayer.exe"
CAMERA = "CharterStreamerCamera.dll"
SETUP = "CharterMediaPlayer-1.1.0-Setup.exe"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(*args):
    return subprocess.run(
        args, stdin=subprocess.DEVNULL, capture_output=True, timeout=45,
        creationflags=subprocess.CREATE_NO_WINDOW,
    )


def main():
    compiler = sys.argv[1] if len(sys.argv) > 1 else shutil.which("ISCC.exe")
    if not compiler:
        raise SystemExit("Pass the path to ISCC.exe after building Charter.")
    test_id = str(uuid.uuid4()).upper()
    namespace = "Software\\CharterInstallerTest-" + test_id
    server_key = namespace + "\\Server"
    class_view = winreg.KEY_WOW64_64KEY
    mutex_name = "Local\\CharterInstallerTest-" + test_id
    script = (ROOT / "installer" / "CharterMediaPlayer.iss").read_text(encoding="utf-8")
    script = (script.replace("CBBD77EA-6212-49EE-9433-97257FC637CF", test_id)
              .replace('Software\\SuperNetwork\\CharterMediaPlayer', namespace)
              .replace('Software\\Classes\\CLSID\\{E63FE79F-F400-4120-B2D1-E282BB60418B}\\InprocServer32', server_key)
              .replace('Local\\SuperNetwork.CharterMediaPlayer.SingleInstance,Local\\SuperNetwork.CharterMediaPlayer.Running', mutex_name))
    # Keep the file and registry decisions, isolate shortcuts and executable
    # hooks so the fixture never changes the user's Charter installation.
    for section, following in (("Icons", "Run"), ("Run", "UninstallRun"), ("UninstallRun", "Code")):
        start = script.index("[" + section + "]")
        end = script.index("[" + following + "]", start)
        script = script[:start] + script[end:]
    api = ctypes.WinDLL("kernel32", use_last_error=True)
    api.CreateMutexW.argtypes = (ctypes.c_void_p, ctypes.c_int, ctypes.c_wchar_p)
    api.CreateMutexW.restype = ctypes.c_void_p
    api.CloseHandle.argtypes = (ctypes.c_void_p,)
    api.FreeLibrary.argtypes = (ctypes.c_void_p,)
    with tempfile.TemporaryDirectory(prefix="setup-update-", dir=STAGE) as folder:
        scratch = Path(folder)
        install = scratch / "installed"
        payload = scratch / ".build-stage"
        payload.mkdir()
        (scratch / "installer").mkdir()
        (scratch / "assets").mkdir()
        iss = scratch / "installer" / "CharterMediaPlayer.iss"
        iss.write_text(script.replace(
            r"DefaultDirName={localappdata}\Programs\Charter Media Player",
            "DefaultDirName=" + str(install),
        ), encoding="utf-8-sig")
        shutil.copy2(STAGE / PROGRAM, payload / PROGRAM)
        shutil.copy2(STAGE / CAMERA, payload / CAMERA)
        shutil.copy2(ROOT / "release.json", scratch / "release.json")
        shutil.copy2(ROOT / "assets" / "CharterMediaPlayer.ico", scratch / "assets")

        def compile_setup():
            result = run(compiler, "/Q", str(iss))
            if result.returncode:
                raise AssertionError(result.stdout.decode(errors="replace") +
                                     result.stderr.decode(errors="replace"))

        def apply_setup(name, expected, success=True):
            log = scratch / (name + ".log")
            result = run(str(scratch / "build" / SETUP), "/VERYSILENT", "/SUPPRESSMSGBOXES",
                         "/NORESTART", "/SP-", "/DIR=" + str(install), "/LOG=" + str(log))
            details = log.read_text(encoding="utf-8-sig", errors="replace")
            assert (result.returncode == 0) == success, details
            assert "Charter files to install: " + expected in details, details
            assert "RestartManager" not in details, details
            return details

        mutex = None
        loaded_camera = None
        try:
            compile_setup()
            apply_setup("fresh", "program=1, camera=1, metadata=1")
            old_copy = install / "camera" / digest(payload / CAMERA) / CAMERA
            assert old_copy.is_file()
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, namespace) as key:
                assert winreg.QueryValueEx(key, "CameraVersion")[0].lower() == digest(payload / CAMERA)
            legacy_copy = install / CAMERA
            shutil.copy2(old_copy, legacy_copy)
            loaded_camera = ctypes.WinDLL(str(legacy_copy))
            with winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, server_key, 0,
                                   winreg.KEY_SET_VALUE | class_view) as key:
                winreg.SetValueEx(key, "", 0, winreg.REG_SZ, str(legacy_copy))

            program_time = (install / PROGRAM).stat().st_mtime_ns
            metadata_time = (install / "release.json").stat().st_mtime_ns
            mutex = api.CreateMutexW(None, False, mutex_name)
            assert mutex
            with (payload / CAMERA).open("ab") as fixture:
                fixture.write(b"camera update fixture")
            compile_setup()
            apply_setup("camera-only", "program=0, camera=1, metadata=0")
            new_copy = install / "camera" / digest(payload / CAMERA) / CAMERA
            assert new_copy.is_file() and old_copy.is_file() and legacy_copy.is_file()
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, server_key, 0,
                                winreg.KEY_QUERY_VALUE | class_view) as key:
                assert Path(winreg.QueryValueEx(key, "")[0]) == new_copy
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, namespace) as key:
                assert winreg.QueryValueEx(key, "CameraVersion")[0].lower() == digest(payload / CAMERA)
            assert (install / PROGRAM).stat().st_mtime_ns == program_time
            assert (install / "release.json").stat().st_mtime_ns == metadata_time
            apply_setup("up-to-date", "program=0, camera=0, metadata=0")

            with (payload / PROGRAM).open("ab") as fixture:
                fixture.write(b"program update fixture")
            compile_setup()
            details = apply_setup("charter-running", "program=1, camera=0, metadata=0", False)
            assert "Quit Charter Media Player" in details
            api.CloseHandle(mutex)
            mutex = None
            apply_setup("program-only", "program=1, camera=0, metadata=0")
            assert digest(install / PROGRAM) == digest(payload / PROGRAM)
        finally:
            if mutex:
                api.CloseHandle(mutex)
            if loaded_camera:
                api.FreeLibrary(loaded_camera._handle)
            legacy_copy = install / CAMERA
            if legacy_copy.exists():
                legacy_copy.unlink()
            uninstaller = next(install.glob("unins*.exe"), None)
            if uninstaller:
                removed = run(str(uninstaller), "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART")
                assert removed.returncode == 0
            for key in (server_key, namespace):
                try:
                    winreg.DeleteKeyEx(winreg.HKEY_CURRENT_USER, key, class_view)
                except FileNotFoundError:
                    pass
    print("Passed: fresh install, camera-only update while the old DLL is loaded, no-op update, and app-only update.")


if __name__ == "__main__":
    main()
