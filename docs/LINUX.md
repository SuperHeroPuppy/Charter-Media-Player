# Charter Media Player for Linux

Use the [linux branch](https://github.com/SuperHeroPuppy/Charter-Media-Player/tree/linux)
for the source and build commands in this guide.

The current test build is **1.1.0 Linux preview 3**, targeting Ubuntu 24.04
x86_64. It includes the desktop sidebar, searchable library table, artwork,
stars/likes, playlists, per-playlist blacklists, queue editing, Smart Shuffle,
repeat, and a centered playback bar. Single-click selects; double-click plays.
Multi-selection supports deletion and drag reordering. Playlist removal keeps
the underlying media file.

Downloads supports YouTube links and song-name searches, with preview results
and a separate queue. Choose Set up downloads once to install the downloader
and runtime. Settings can update that support, manage custom JSON themes, and
open the desktop's sound settings. All control icons are embedded PNG assets.

The app compiles the first-party CharterGAPI C core and uses its color blending
for themed highlights. Its source snapshot lives in `components/CharterGAPI`.

Install development packages, build, and run the display-free checks:

```sh
sudo apt install build-essential pkg-config libgtk-4-dev libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libjson-glib-dev
make all test-assets test-layout test-style
./build/charter-media-player
```

`tools/build-ubuntu.ps1` builds a `.deb` and portable `.tar.gz` using Docker on
Windows and places them in the sibling `Builds/Linux` folder. The `.deb` installs
the media runtime dependencies. Portable users should follow its included
README and run `run.sh` after extracting the entire archive.

Imports are copied into `$XDG_DATA_HOME/charter-media-player/Music` (normally
`~/.local/share/charter-media-player/Music`). Preferences, playlists, themes, and
cached artwork use the same app data area. Opening an external file plays it
without importing it. Video uses a separate window with fullscreen support.
MPRIS exposes playback to desktop media controls.

Linux remains a preview. Library synchronization, Discord presence, the updater,
tray/background modes, and a separate compact external player are still pending.

This source is on the `linux` branch of
[Charter Media Player](https://github.com/SuperHeroPuppy/Charter-Media-Player/tree/linux).
