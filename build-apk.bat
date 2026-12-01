@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1

if exist "%LOCALAPPDATA%\CharterBuildTools\jdk-17\bin\java.exe" set "JAVA_HOME=%LOCALAPPDATA%\CharterBuildTools\jdk-17"
if not defined JAVA_HOME if exist "%LOCALAPPDATA%\CharterBuildTools\jdk-21\bin\java.exe" set "JAVA_HOME=%LOCALAPPDATA%\CharterBuildTools\jdk-21"
if exist "C:\Program Files\Java\jdk-17\bin\java.exe" set "JAVA_HOME=C:\Program Files\Java\jdk-17"
if not defined ANDROID_HOME if exist "%LOCALAPPDATA%\CharterBuildTools\AndroidSdk" set "ANDROID_HOME=%LOCALAPPDATA%\CharterBuildTools\AndroidSdk"
if not defined ANDROID_HOME if exist "%LOCALAPPDATA%\Android\Sdk" set "ANDROID_HOME=%LOCALAPPDATA%\Android\Sdk"

set "GRADLE_COMMAND="
if exist "gradlew.bat" set "GRADLE_COMMAND=%CD%\gradlew.bat"
if not defined GRADLE_COMMAND if exist "%LOCALAPPDATA%\CharterBuildTools\gradle-8.13\bin\gradle.bat" set "GRADLE_COMMAND=%LOCALAPPDATA%\CharterBuildTools\gradle-8.13\bin\gradle.bat"
if not defined GRADLE_COMMAND where gradle.bat >nul 2>nul && set "GRADLE_COMMAND=gradle.bat"

if not defined GRADLE_COMMAND (
    echo Gradle was not found. Install Gradle or add a Gradle wrapper to this project.
    set "BUILD_RESULT=1"
    goto finish
)
if not defined ANDROID_HOME (
    echo Android SDK was not found. Install it with Android Studio first.
    set "BUILD_RESULT=1"
    goto finish
)

echo Building Charter Media Player for Android...
call "%GRADLE_COMMAND%" --console=plain :app:assembleDebug
if errorlevel 1 (
    echo Android build failed.
    set "BUILD_RESULT=1"
    goto finish
)

for %%I in ("%~dp0..\Builds\Android") do set "BUILD_DIR=%%~fI"
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
if not exist "%BUILD_DIR%" (
    echo Could not create the Builds folder.
    set "BUILD_RESULT=1"
    goto finish
)
copy /y "app\build\outputs\apk\debug\app-debug.apk" "%BUILD_DIR%\CharterMediaPlayer-android-debug.apk" >nul
if errorlevel 1 (
    echo Could not copy the APK to the Builds folder.
    set "BUILD_RESULT=1"
    goto finish
)

echo.
echo APK ready: %BUILD_DIR%\CharterMediaPlayer-android-debug.apk
set "BUILD_RESULT=0"

:finish
popd
if /i not "%~1"=="--no-pause" pause
exit /b %BUILD_RESULT%
