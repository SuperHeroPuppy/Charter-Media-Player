#!/bin/sh
set -eu

if ! command -v python3 >/dev/null 2>&1 || ! command -v ffmpeg >/dev/null 2>&1 || ! command -v curl >/dev/null 2>&1; then
    if command -v pkexec >/dev/null 2>&1 && command -v apt-get >/dev/null 2>&1; then
        pkexec "$(command -v apt-get)" install -y --no-install-recommends python3 ffmpeg curl ca-certificates
    elif command -v pkcon >/dev/null 2>&1; then
        pkcon install -y python3 ffmpeg curl ca-certificates
    else
        echo 'Install python3, ffmpeg, curl and ca-certificates with your software manager, then try setup again.'
        exit 1
    fi
fi

python3 - "$1" <<'PY'
import hashlib
import fcntl
import json
import os
from pathlib import Path
import platform
import re
import sys
import tempfile
import urllib.request
import zipfile

if platform.machine().lower() not in ('x86_64', 'amd64'):
    raise RuntimeError('This build requires a 64-bit Intel or AMD computer')

directory = Path(sys.argv[1])
directory.mkdir(parents=True, exist_ok=True)
lock = open(directory.parent / 'setup.lock', 'a')
fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
versions = {}

def request(url):
    return urllib.request.urlopen(urllib.request.Request(url, headers={
        'User-Agent': 'Charter-Media-Player', 'Accept': 'application/vnd.github+json'
    }), timeout=60)

for repository, name, output in (
    ('yt-dlp/yt-dlp', 'yt-dlp_linux', 'yt-dlp'),
    ('denoland/deno', 'deno-x86_64-unknown-linux-gnu.zip', 'deno'),
):
    with request('https://api.github.com/repos/' + repository + '/releases/latest') as response:
        release = json.load(response)
    asset = next(item for item in release['assets'] if item['name'] == name)
    digest = asset.get('digest', '')
    if not re.fullmatch(r'sha256:[0-9a-f]{64}', digest):
        raise RuntimeError('The publisher did not provide a verifiable download checksum')
    url = asset['browser_download_url']
    if not url.startswith('https://github.com/' + repository + '/releases/download/'):
        raise RuntimeError('Unexpected download source')
    descriptor, temporary = tempfile.mkstemp(prefix='.download-', dir=directory)
    payload = Path(temporary)
    try:
        checksum = hashlib.sha256()
        with os.fdopen(descriptor, 'wb') as target, request(url) as response:
            while True:
                chunk = response.read(1024 * 1024)
                if not chunk:
                    break
                checksum.update(chunk)
                target.write(chunk)
        if checksum.hexdigest() != digest[7:]:
            raise RuntimeError('The downloaded file did not match its publisher checksum')
        destination = directory / output
        if output == 'deno':
            # Extract only the executable into a fixed destination, never archive paths.
            with zipfile.ZipFile(payload) as archive:
                info = archive.getinfo('deno')
                if info.file_size > 300 * 1024 * 1024:
                    raise RuntimeError('Unexpected runtime size')
                with archive.open(info) as source, open(directory / '.deno-ready', 'wb') as target:
                    while True:
                        chunk = source.read(1024 * 1024)
                        if not chunk:
                            break
                        target.write(chunk)
            (directory / '.deno-ready').chmod(0o755)
            os.replace(directory / '.deno-ready', destination)
        else:
            payload.chmod(0o755)
            os.replace(payload, destination)
        versions[output] = {'version': release['tag_name'], 'sha256': digest[7:]}
        print(output + ' ' + release['tag_name'] + ' installed', flush=True)
    finally:
        payload.unlink(missing_ok=True)
        (directory / '.deno-ready').unlink(missing_ok=True)

(directory.parent / 'versions.json').write_text(json.dumps(versions, indent=2), encoding='utf-8')
print('Download support is ready.', flush=True)
PY
