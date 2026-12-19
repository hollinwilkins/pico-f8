#!/bin/sh
# Re-record the frame hashes of the game's replay test after an intended
# change to the game or the GPU model. Look at the frames before committing:
#   build-debug/tools/pf8frame png <frames> <n> out.png
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD="$ROOT/build-${1:-debug}"
cmake --build "$BUILD" --target hedgehog pf8frame
FRAMES="$BUILD/tests/replay_hedgehog.frames"
"$BUILD/game/hedgehog" --headless --replay "$ROOT/tests/replays/hedgehog.log" --record-frames "$FRAMES"
"$BUILD/tools/pf8frame" hashes "$FRAMES" "$ROOT/tests/replays/hedgehog.hashes"
