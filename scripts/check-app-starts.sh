#!/bin/sh
# Starts the app without a screen, lets it draw a few frames and checks that it saved a picture of its window. Works
# on macOS, Linux and Windows (in Git Bash).
#
#   scripts/check-app-starts.sh PROGRAM
set -eu
program=$1
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

# Its settings and autosave go in the temporary folder, not in yours.
export HOME="$dir" XDG_DATA_HOME="$dir" APPDATA="$dir"
export SDL_VIDEO_DRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIO_DRIVER=dummy
export CHESS_GUI_SCREENSHOT="$dir/window.bmp"
# Git Bash hands Windows programs a Windows path in arguments but not in every variable, so convert these ourselves.
if command -v cygpath > /dev/null; then
    APPDATA=$(cygpath -w "$dir")
    CHESS_GUI_SCREENSHOT=$(cygpath -w "$dir/window.bmp")
fi

"$program"
if [ ! -s "$dir/window.bmp" ]; then
    echo "The app ran but didn't draw its window"
    exit 1
fi
echo "The app starts and draws its window"
