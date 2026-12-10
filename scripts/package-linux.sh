#!/bin/sh
# Builds the Linux release package: the app, its piece sets and licenses in a .tar.gz.
#
#   scripts/package-linux.sh [BUILD_DIR]      (default build-release; the package goes in BUILD_DIR/packages)
#
# SDL3's build needs X11, Wayland and audio headers first: scripts/install-sdl-build-deps.sh installs them on Ubuntu.
set -eu
out=${1:-build-release}

cmake -S . -B "$out" -DCMAKE_BUILD_TYPE=Release -DCHESS_BUNDLE_SDL=ON -DCMAKE_SKIP_INSTALL_ALL_DEPENDENCY=ON
cmake --build "$out" --parallel --target chess_gui

# Check it before packaging: SDL and libwebp are linked in, and every library it does need is there.
ldd "$out/chess-from-scratch"
echo "Newest glibc symbol it uses: $(objdump -T "$out/chess-from-scratch" | grep -o 'GLIBC_[0-9.]*' | sort -V | tail -1)"
outside=$(ldd "$out/chess-from-scratch" | grep -i -E 'sdl|webp|not found' || true)
if [ -n "$outside" ]; then
    echo "The app links libraries a user won't have:"
    echo "$outside"
    exit 1
fi

(cd "$out" && cpack)
mkdir -p "$out/packages"
cp "$out"/chess-from-scratch-*.tar.gz "$out"/chess-from-scratch-*.sha256 "$out/packages/"
ls -l "$out/packages"
