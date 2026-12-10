#!/bin/sh
# Builds the macOS release package: one app for Apple silicon and Intel Macs (macOS 11 or later), on a disk image.
#
#   scripts/package-macos.sh [BUILD_DIR]      (default build-release; the disk image goes in BUILD_DIR/packages)
#
# libwebp's build can't target two architectures at once (its SIMD checks fail for one of them, and it then turns
# SSE2 off, which breaks the Intel half), so the app is built once per architecture and lipo joins the two programs.
set -eu
out=${1:-build-release}
app="Chess from Scratch.app"
program="$app/Contents/MacOS/Chess from Scratch"

for arch in arm64 x86_64; do
    cmake -S . -B "$out/$arch" -DCMAKE_BUILD_TYPE=Release -DCHESS_BUNDLE_SDL=ON -DCMAKE_SKIP_INSTALL_ALL_DEPENDENCY=ON \
        -DCMAKE_OSX_ARCHITECTURES=$arch -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
    rm -f "$out/$arch/$program" # relink it: a previous run replaced the arm64 one with the universal program
    cmake --build "$out/$arch" --parallel --target chess_gui
done

# The arm64 build's bundle becomes the universal one.
lipo -create "$out/arm64/$program" "$out/x86_64/$program" -output "$out/universal-program"
mv "$out/universal-program" "$out/arm64/$program"
codesign --force --sign - "$out/arm64/$app"

# Check it before packaging: both architectures, a valid signature, and no libraries outside the system.
lipo -archs "$out/arm64/$program"
codesign --verify --strict --verbose=2 "$out/arm64/$app"
otool -L "$out/arm64/$program"
# Library lines are indented; the others name the file and architecture.
outside=$(otool -L "$out/arm64/$program" | grep -E '^[[:space:]]' | grep -v -E '^[[:space:]]+(/usr/lib/|/System/Library/)' || true)
if [ -n "$outside" ]; then
    echo "The app links libraries a user won't have:"
    echo "$outside"
    exit 1
fi

# hdiutil, which makes the disk image, is sometimes busy on CI runners, so try a few times.
attempt=1
until (cd "$out/arm64" && cpack); do
    if [ $attempt -ge 3 ]; then exit 1; fi
    echo "cpack failed (attempt $attempt), trying again"
    attempt=$((attempt + 1))
    sleep 15
done
mkdir -p "$out/packages"
cp "$out"/arm64/chess-from-scratch-*.dmg "$out"/arm64/chess-from-scratch-*.sha256 "$out/packages/"
ls -l "$out/packages"
