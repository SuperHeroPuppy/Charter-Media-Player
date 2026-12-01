# EasyShare

EasyShare shares media between Windows Charter users. It supports download
codes for online sources and share files for original media that can be
imported offline. It does not upload your library to a server.

## Share a song or video

Right-click the media in Library, a playlist, or the queue and choose
**EasyShare**.

- **Copy code** shares a reference to the original download source, including
  the title, creator, and selected media format. The recipient needs Internet
  access to download it. These codes start with `ES1-`.
- **Save share file** includes the original media bytes and its metadata in a
  `.cshare` file. Send the file together with its short `ESF1-` code. The
  recipient can import it without Internet access. Use this for imported files,
  edited media, unavailable online sources, or an exact copy of the original.

Source codes vary in length because they contain metadata. EasyShare shortens
YouTube references and compresses larger metadata when that makes the code
smaller. Offline share-file codes are 21 characters; the actual media travels
in the separate file.

## Receive media

Open **EasyShare** from the upper-right corner of Library or Downloads.

1. Paste the code or a complete EasyShare link.
2. For a download code, review the media and choose **Download media**. Progress
   appears in Downloads.
3. For a share-file code, choose **Choose share file** and select the `.cshare`
   file your friend sent. Charter verifies that the file matches the code.

You can also choose **Open share file** directly. Charter checks its integrity
and imports it into your library. Existing library files are preserved.

A code cannot recreate a missing media file by itself. A source code needs an
available online source; a share-file code needs its corresponding `.cshare`.
Re-downloading from a source can produce different encoded bytes; use a share
file when you need the original file exactly.

## Discord integration

In **Settings > Discord Rich Presence > Options**:

- **Hide blacklisted** clears your Discord activity while playing or pausing
  media blacklisted in Library or any playlist. Titles, artwork, timing, and
  EasyShare links are all hidden. Navigating to another page does not reveal it.
- **EasyShare button** exposes a share link for the current media when a code
  is available. Imported media requires you to create and send a share file
  first. Very long reference codes may require a share file to fit Discord's
  button-link limit.

Both options default to Off and are saved automatically. The privacy option
takes precedence over EasyShare.

Discord buttons open URLs; they cannot write a code to the recipient's
clipboard. If you arrived here from a Discord button, copy the complete address
from your browser and paste it into Charter's EasyShare window. The code is
included after `#code=` in that link. You can also copy the button's link where
your Discord client provides that action.

## Offline tool

Windows builds and the installer include `EasyShareTool.exe`. It never starts
the downloader or contacts a server.

```bat
EasyShareTool.exe --pack "song.wav" "song.cshare" "Song title" "Creator"
EasyShareTool.exe --unpack "song.cshare" "Received media"
EasyShareTool.exe --unpack "song.cshare" "Received media" "ESF1-your-file-code"
EasyShareTool.exe --decode "ES1-your-download-code"
```

Replace the example codes with the real codes. `--pack` prints the file code;
`--unpack` restores original media and Charter metadata; `--decode` inspects an
online reference offline and displays its source URL and metadata. Fetching
that online source still requires Internet access.

Share files stream media in bounded chunks and use a full SHA-256 checksum to
detect corruption. Incoming filenames are sanitized, package paths cannot
choose directories, and a failed or cancelled import does not leave partial
media in the library. `.charter-meta` and optional `.easyshare-cover.*` files
preserve Charter metadata alongside the imported media.
