#!/bin/sh
# Regenerates docs/images (Linux, after building with -DSSA_BUILD_TESTS=ON).
# Needs python3 with pillow, cairocffi and playwright (Chromium), and ffmpeg.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
WORK=$(mktemp -d)
python3 "$ROOT/tools/docs/make_media.py" "$WORK/media"
python3 "$ROOT/tools/docs/shots.py" "$ROOT" "$WORK"
rm -rf "$WORK"
