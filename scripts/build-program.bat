@echo off
setlocal
cd /d "%~dp0.."

echo Building Charter Media Player...

where gcc >nul 2>nul
if errorlevel 1 if exist "C:\msys64\ucrt64\bin\gcc.exe" set "PATH=C:\msys64\ucrt64\bin;%PATH%"

where gcc >nul 2>nul
if errorlevel 1 (
    echo.
    echo GCC was not found. Install the MSYS2 UCRT64 toolchain or run this file
    echo from an MSYS2 UCRT64 shell.
    exit /b 1
)

if not exist build mkdir build

set "BUILD_OUTPUT=build\CharterMediaPlayer.exe"
if not "%~1"=="" set "BUILD_OUTPUT=%~1"

windres resources\CharterMediaPlayer.rc -I resources -O coff -o build\CharterMediaPlayer_resources.o
if errorlevel 1 (
    echo.
    echo Resource compilation failed.
    exit /b 1
)

gcc src\main.c src\easyshare_codec.c components\CharterGAPI\src\charter_gapi.c components\CharterGAPI\src\charter_gapi_core.c build\CharterMediaPlayer_resources.o -Isrc -Iresources -Icomponents\CharterGAPI\include -O2 -std=c11 -Wall -Wextra -Wpedantic -municode -mwindows ^
    -lgdi32 -lcomctl32 -lshell32 -lole32 -loleaut32 -luuid -lwinmm -ldwmapi -luxtheme -lurlmon -lmfplat -lmfreadwrite -lmfplay -lmfuuid -lpropsys -lmsimg32 -ladvapi32 -lcomdlg32 -lws2_32 -liphlpapi -lbcrypt -lcabinet ^
    -o "%BUILD_OUTPUT%"

set BUILD_RESULT=%ERRORLEVEL%
del /q build\CharterMediaPlayer_resources.o >nul 2>nul

if not "%BUILD_RESULT%"=="0" (
    echo.
    echo Build failed.
    exit /b %BUILD_RESULT%
)

echo.
echo Build complete: %BUILD_OUTPUT%
gcc tools\easyshare_tool.c src\easyshare_codec.c -Isrc -O2 -std=c11 -Wall -Wextra -Wpedantic -municode -lbcrypt -lcabinet -o build\EasyShareTool.exe
if errorlevel 1 exit /b 1
echo Offline tool ready: build\EasyShareTool.exe
