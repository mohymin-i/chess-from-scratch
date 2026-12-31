#!/bin/sh
# Builds the Windows release package: the app, its piece sets and licenses in a .zip. Run it in Git Bash (it comes with
# Git for Windows), with Visual Studio's C++ tools and CMake installed.
#
#   scripts/package-windows.sh [BUILD_DIR]      (default build-release; the package goes in BUILD_DIR/packages)
set -eu
out=${1:-build-release}

cmake -S . -B "$out" -DCMAKE_BUILD_TYPE=Release -DCHESS_BUNDLE_SDL=ON -DCMAKE_SKIP_INSTALL_ALL_DEPENDENCY=ON
cmake --build "$out" --config Release --parallel --target chess_gui

# Visual Studio puts the program in a folder named after the configuration; Ninja doesn't.
program=$out/Release/chess-from-scratch.exe
if [ ! -f "$program" ]; then program=$out/chess-from-scratch.exe; fi

# Check it before packaging: SDL and the C++ runtime are linked in, and it starts. The names of the DLLs a program
# needs are plain text inside it.
outside=$(grep -a -o -i -E '(vcruntime|msvcp|concrt|libc\+\+|libstdc\+\+|libgcc|libunwind|libwinpthread|sdl3)[a-z0-9_-]*\.dll' \
    "$program" | sort -u || true)
if [ -n "$outside" ]; then
    echo "The app links libraries a user won't have:"
    echo "$outside"
    exit 1
fi
scripts/check-app-starts.sh "$program"

# The cpack that belongs to this cmake: Chocolatey, on GitHub's runners among others, has another program by that name.
cpack=$(dirname "$(command -v cmake)")/cpack
(cd "$out" && "$cpack" -C Release)
mkdir -p "$out/packages"
cp "$out"/chess-from-scratch-*.zip "$out"/chess-from-scratch-*.sha256 "$out/packages/"
ls -l "$out/packages"
