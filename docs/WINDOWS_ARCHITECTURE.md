# Architecture

Charter Media Player is a native Win32 C application. Its source is organized as
a deliberate unity build: `src/main.c` includes focused implementation fragments
into one translation unit.

This keeps the existing application-wide Win32 state private while making each
feature area independently navigable. It also avoids publishing a large internal
ABI made only of global window handles and callback helpers.

## Source map

| File | Responsibility |
| --- | --- |
| `src/charter_internal.h` | Platform headers, IDs, shared types, private state, and forward declarations |
| `src/core.inc.c` | General helpers, asynchronous metadata/thumbnail loading, session caching, and track allocation |
| `src/player_layout.inc.c` | Shared playback-button, seek, and volume geometry across DPI and window sizes |
| `src/themes.inc.c` | Theme palettes, JSON import/export, folder watching, persistence, and builder state |
| `src/windows_integration.inc.c` | Per-user Open With and Default Apps registration |
| `src/downloads.inc.c` | yt-dlp/FFmpeg preparation, download workers, formats, and resolutions |
| `src/download_queue.inc.c` | Playlist expansion, growable download queue, shared format snapshots, worker limits, and process cleanup |
| `src/matching.inc.c` | Spotify title lookup and YouTube candidate search for the results pane |
| `src/library.inc.c` | Library scans, playlists, liked/starred state, and deletion |
| `src/video.inc.c` | MFPlay callbacks and the dedicated video window |
| `src/discord_art.inc.c` | Artwork preparation for Discord presence |
| `src/playback.inc.c` | Audio decoding, waveOut playback, transport controls, and Discord IPC |
| `src/media_keys.inc.c` | Windows media-key handling and priority-key integration |
| `src/standalone.inc.c` | Dedicated video/audio process launch and small-player setup |
| `src/app_lifecycle.inc.c` | App-data paths, refresh flow, folder actions, and imports |
| `src/ui_controls.inc.c` | Fonts, drawing helpers, buttons, inputs, sliders, and list customization |
| `src/ui_shell.inc.c` | Main layout, settings, dialogs, painting, and the primary window procedure |
| `src/main.c` | Unity assembly, window-class registration, initialization, and `wWinMain` |
| `components/CharterGAPI` | First-party portable color/layout core and Win32 drawing helpers |

## Runtime isolation

Audio decoding runs on its own worker and the active player retains a path/title/
artist snapshot that is independent from the current Library allocation. A scan,
filter, playlist change, or download-triggered refresh can therefore rebuild the
visible model without invalidating active playback.

The same executable starts in library, video, or direct-audio mode. Video and
direct-audio modes run in separate processes, skip the library scan and download
UI, and do not claim the library's single-instance window. A library video sends
transport, seek, and volume commands to its child process. The child reports
position and completion back to the library. The video window stays open at the
end until the user closes it or plays another item.

Downloader jobs also own their command, process, and worker handles. Jobs run
concurrently and report completion independently to the UI thread.

## Runtime data

User media, playlists, downloaded tools, and preferences live under
`%LOCALAPPDATA%\Charter Media Player`. The Settings migrator moves a legacy
`%LOCALAPPDATA%\Charter Music Browser` tree and rewrites stored playlist paths.
Runtime data is not stored in the repository.
Theme JSON and the active-theme selection live in its `Themes` subfolder.

## Build flow

The resource compiler embeds the manifest, application icon, and UI icons. GCC
then compiles `src/main.c`; its included fragments are not compiled separately.
This is why their filenames end in `.inc.c`.

The supplied ICO files are embedded directly. The Makefile treats every ICO as a
resource dependency.

CharterGAPI is maintained as a separate project. Charter compiles its local
`components/CharterGAPI` snapshot, and `scripts/sync-gapi.ps1` copies updated
source from the sibling project into that snapshot.

The Windows installer goes in `build/`. Compiled package inputs and test
executables stay in `.build-stage/`. Both directories are ignored by Git.

`build-all.bat` calls `scripts/build-program.bat` once and then
`scripts/build-installer.ps1` to package the executable and camera DLL with the
Inno Setup script in `installer/`. The installer uses a stable per-user AppId
and installs `release.json` for a future updater.
