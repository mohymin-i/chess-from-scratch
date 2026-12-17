#!/bin/sh
# Headers SDL3 needs to build on Ubuntu with X11, Wayland and audio support (from SDL's docs/README-linux.md). SDL
# loads these libraries when the app starts rather than linking them, so the app still runs where some are missing.
set -eu
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
    libasound2-dev libpulse-dev libpipewire-0.3-dev \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev \
    libxkbcommon-dev libwayland-dev libdecor-0-dev \
    libdrm-dev libgbm-dev libgl1-mesa-dev libgles2-mesa-dev libegl1-mesa-dev \
    libdbus-1-dev libibus-1.0-dev libudev-dev libfribidi-dev libthai-dev
