#!/bin/sh
# One-time setup of the tools pico-f8 builds with.
#
#   scripts/setup.sh          submodules, Calyx compiler, xPack RISC-V GCC
#
# The C libraries the desktop runtime needs (wgpu-native, GLFW, libpng) are
# downloaded by CMake on first configure; nothing to do here for them.
# Needs: git, cargo (Rust), curl, tar. Verilator for the simulation tests.
set -eu

ROOT=$(cd "$(dirname "$0")/.." && pwd)
TOOLS="$ROOT/.tools"
XPACK_VERSION=15.2.0-1

echo "== submodules"
git -C "$ROOT" submodule update --init third_party/calyx third_party/cv32e40p

echo "== Calyx compiler (cargo build, takes a few minutes the first time)"
(cd "$ROOT/third_party/calyx" && cargo build --release --bin calyx)

echo "== xPack RISC-V GCC $XPACK_VERSION"
case "$(uname -s)-$(uname -m)" in
    Linux-x86_64)  PLAT=linux-x64 ;;
    Linux-aarch64) PLAT=linux-arm64 ;;
    Darwin-arm64)  PLAT=darwin-arm64 ;;
    Darwin-x86_64) PLAT=darwin-x64 ;;
    *) echo "unsupported platform $(uname -s)-$(uname -m)"; exit 1 ;;
esac
DEST="$TOOLS/xpack-riscv-none-elf-gcc-$XPACK_VERSION"
if [ ! -x "$DEST/bin/riscv-none-elf-gcc" ]; then
    mkdir -p "$TOOLS"
    FILE="xpack-riscv-none-elf-gcc-$XPACK_VERSION-$PLAT.tar.gz"
    URL="https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases/download/v$XPACK_VERSION/$FILE"
    curl -fsSL -o "$TOOLS/$FILE" "$URL"
    curl -fsSL -o "$TOOLS/$FILE.sha" "$URL.sha"
    (cd "$TOOLS" && if command -v sha256sum >/dev/null; then sha256sum -c "$FILE.sha"; else shasum -a 256 -c "$FILE.sha"; fi)
    tar -xzf "$TOOLS/$FILE" -C "$TOOLS"
    rm "$TOOLS/$FILE" "$TOOLS/$FILE.sha"
fi
"$DEST/bin/riscv-none-elf-gcc" --version | head -1

echo "== checks"
command -v verilator >/dev/null && verilator --version || echo "verilator not found: simulation tests will be skipped"
command -v ninja >/dev/null || echo "ninja not found: install it (apt install ninja-build / brew install ninja)"
echo "setup done"
