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

if not exist .build-stage mkdir .build-stage

set "BUILD_OUTPUT=.build-stage\CharterMediaPlayer.exe"
if not "%~1"=="" set "BUILD_OUTPUT=%~1"
for %%F in ("%BUILD_OUTPUT%") do set "CAMERA_OUTPUT=%%~dpFCharterStreamerCamera.dll"

windres resources\CharterMediaPlayer.rc -I resources -O coff -o .build-stage\CharterMediaPlayer_resources.o
if errorlevel 1 (
    echo.
    echo Resource compilation failed.
    exit /b 1
)

gcc src\main.c components\CharterGAPI\src\charter_gapi.c components\CharterGAPI\src\charter_gapi_core.c .build-stage\CharterMediaPlayer_resources.o -Isrc -Iresources -Icomponents\CharterGAPI\include -O2 -std=c11 -Wall -Wextra -Wpedantic -municode -mwindows ^
    -lgdi32 -lcomctl32 -lshell32 -lole32 -loleaut32 -luuid -lwinmm -ldwmapi -luxtheme -lurlmon -lmfplat -lmfreadwrite -lmfplay -lmfuuid -lpropsys -lmsimg32 -ladvapi32 -lcomdlg32 -lws2_32 -liphlpapi -lbcrypt ^
    -Wl,--no-insert-timestamp -o "%BUILD_OUTPUT%"

set BUILD_RESULT=%ERRORLEVEL%
del /q .build-stage\CharterMediaPlayer_resources.o >nul 2>nul

if not "%BUILD_RESULT%"=="0" (
    echo.
    echo Build failed.
    exit /b %BUILD_RESULT%
)

g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -shared -static src\camera_filter.cpp ^
    -lstrmiids -lole32 -loleaut32 -luuid -ladvapi32 -Wl,--no-insert-timestamp -o "%CAMERA_OUTPUT%"
if errorlevel 1 exit /b 1

echo.
echo Build complete: %BUILD_OUTPUT%
