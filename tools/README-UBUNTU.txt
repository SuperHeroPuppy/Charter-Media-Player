Charter Media Player for Ubuntu 24.04 (x86_64)
R 1.1.0 - Linux preview 3
Close the old Charter window before opening this build. Settings > About
shows Linux preview 3. Your existing library and settings use the same folder.

Choose one package:

  .deb: sudo apt install ./charter-media-player_1.1.0~preview3_amd64.deb
        Then launch Charter Media Player from the applications menu.

  .tar.gz: Extract the archive and run ./run.sh in its folder.
           First install dependencies:
           sudo apt update
           sudo apt install libgtk-4-1 libgtk-4-media-gstreamer libjson-glib-1.0-0 gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-libav

Open Downloads and choose Set up downloads once. Charter installs the current
official downloader and its YouTube runtime in your own Charter data folder.
If media support is missing, your desktop may ask permission to install it.
Settings > Downloads can update this support later if a website changes.

This pass follows the Windows layout more closely:
  - Fixed-size, theme-colored icons and compact 32px library actions.
  - Aligned library headings, proportional Artist column, pinned Actions area.
  - Centered transport controls, a bounded timeline, nearby volume and percentage.
  - Fixed cover areas that preserve square, portrait, and wide artwork.
  - Consistent sidebar margins and highlighted starred rows.
  - Smaller left-aligned context menus and playlist-specific remove actions.
  - Two-column Settings with a separate theme builder and Sound settings button.
  - Equal download/search panels and Clear search beside the results heading.
Select media and press Play, or double-click it. In a playlist, its X action or
Delete key removes membership without deleting the media from your library.
The library trash action still asks before deleting media files.

Icons and artwork placeholders are embedded. No loose assets folder is needed.

This preview replaces the old Linux prototype with the desktop sidebar,
library table, artwork, row actions, Downloads, Settings, and a centered bottom
player. It includes playlists, likes/stars, per-playlist blacklist, queue next,
multi-selection deletion and drag reordering, repeat, shuffle and Smart Shuffle,
saved volume, custom JSON themes, and Linux MPRIS media-key integration.

Test Library import, search, double-click playback, queue/history, shuffle,
playlist creation/rename/deletion, Downloads, Settings themes, and opening a
local media file from the file manager. Video has a separate window; double
click or F11 toggles fullscreen and Escape leaves it.

This is a Linux test build, not full Windows feature parity yet. Library
synchronize, Discord presence, updater, tray/background modes, and a separate
compact external player are still pending. Linux controls the audio output.
Theme files use Charter's shared color keys. Fonts still depend on which
families are installed on the Linux computer.

The app was compiled and packaged without launching its GUI on the developer's
Windows machine. Visual and playback testing is for this Ubuntu test pass.

Send the developer a screenshot and a description of anything that looks or
behaves incorrectly. Run from a terminal to capture errors if it fails to open.
