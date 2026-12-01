# Charter Media Player for Android

Use the [android branch](https://github.com/SuperHeroPuppy/Charter-Media-Player/tree/android)
for the source and build commands in this guide.

This branch contains the native Android app. It imports local audio and video
through Android's document picker, remembers access to selected files, and
plays them in a searchable library with play/pause, previous/next, and seek
controls. Library and Playlists use compact navigation cards, Settings has a
gear shortcut, and a floating playback bar keeps repeat, shuffle, Smart Shuffle,
and transport controls together. The persistent hamburger menu contains Import
and View queue. Pull down on the library to refresh it. Media menus include
queue next, add/remove queue entries, playlist membership, and blacklist actions.
Playlists and per-playlist blacklists survive restarts, and playlists can be
renamed or deleted.
Audio continues in the background with Android system media controls. Opening
a media file from Android's Files app plays it without importing it.
The UI uses the first-party CharterGAPI C core through JNI for its palette and
responsive layout sizes. Its source snapshot lives in `components/CharterGAPI`.
It does not yet include the Windows downloader, theme builder, or automatic
updates. The current debug build is version 0.1.4 (version code 10).

Settings > Library synchronize discovers Windows Charter on the same Wi-Fi.
Start synchronization in Windows Settings, then enter its six-digit pairing
code on the phone. Media files and corresponding metadata are copied into
Android's app storage. USB tethering is an alternative connection. A small gear
in the synchronization area opens an optional manual PC address.

Open the project in Android Studio with JDK 17 or 21, Android SDK 36, NDK 27.2, and
CMake 3.22.1. It uses
Android Gradle Plugin 8.13.0, Gradle 8.13, and AndroidX Media3 1.11.1.
Build the `app` module and install on Android 8.0 (API 26) or newer. The
Android branch CI builds a debug APK. On Windows, `build-apk.bat` also builds it
and copies it into the sibling `Builds/Android` folder. This does not install the
APK into an emulator or phone.

Imported files remain in their original location. If a document provider
revokes access or a file is moved, import it again. The app requests no broad
storage permission. Internet permission supports local-network synchronization.

Source: [Android branch](https://github.com/SuperHeroPuppy/Charter-Media-Player/tree/android).
