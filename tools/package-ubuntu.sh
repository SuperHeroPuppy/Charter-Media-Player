#!/bin/sh
set -eu

make -C /source all test-assets test-layout test-style
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
mkdir -p /out

portable="$stage/CharterMediaPlayer-Linux-Ubuntu24.04-x86_64"
mkdir -p "$portable"
cp /source/build/charter-media-player "$portable/"
cp /source/tools/README-UBUNTU.txt "$portable/README.txt"
cat > "$portable/run.sh" <<'EOF'
#!/bin/sh
cd "$(dirname "$0")"
exec ./charter-media-player "$@"
EOF
find "$portable" -type d -exec chmod 755 {} +
find "$portable" -type f -exec chmod 644 {} +
chmod 755 "$portable/run.sh" "$portable/charter-media-player"
tar -C "$stage" -czf /out/CharterMediaPlayer-Linux-Ubuntu24.04-x86_64.tar.gz \
    CharterMediaPlayer-Linux-Ubuntu24.04-x86_64

deb="$stage/deb"
mkdir -p "$deb/DEBIAN" "$deb/usr/bin" \
    "$deb/usr/share/applications" \
    "$deb/usr/share/icons/hicolor/256x256/apps"
cp /source/build/charter-media-player "$deb/usr/bin/charter-media-player"
cp /source/tools/charter-media-player.desktop "$deb/usr/share/applications/"
cp /source/assets/charter-media-player.png \
    "$deb/usr/share/icons/hicolor/256x256/apps/charter-media-player.png"
cat > "$deb/DEBIAN/control" <<'EOF'
Package: charter-media-player
Version: 1.1.0~preview3
Section: sound
Priority: optional
Architecture: amd64
Maintainer: Super's Network
Depends: libc6 (>= 2.34), libgtk-4-1 (>= 4.14), libgtk-4-media-gstreamer, libgstreamer1.0-0, libgstreamer-plugins-base1.0-0, libjson-glib-1.0-0, gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, gstreamer1.0-libav, python3, ca-certificates, ffmpeg, curl
Recommends: gstreamer1.0-plugins-bad
Description: Charter Media Player for Linux
 Play and organize local music and video with queues, playlists, downloads,
 and customizable themes.
EOF
find "$deb" -type d -exec chmod 755 {} +
find "$deb" -type f -exec chmod 644 {} +
chmod 755 "$deb/usr/bin/charter-media-player"
dpkg-deb --build --root-owner-group "$deb" \
    /out/charter-media-player_1.1.0~preview3_amd64.deb
cp /source/tools/README-UBUNTU.txt /out/README.txt
cd /out
sha256sum CharterMediaPlayer-Linux-Ubuntu24.04-x86_64.tar.gz \
    charter-media-player_1.1.0~preview3_amd64.deb > SHA256SUMS
