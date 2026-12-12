#!/usr/bin/env bash
set -euo pipefail

REPO="https://github.com/RegplayzOg/moonlight-rz.git"
SRC="${XDG_DATA_HOME:-$HOME/.local/share}/moonlight-rz"
BIN="$HOME/.local/bin"
APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"

say() { printf '\033[1;35m[moonlight-rz]\033[0m %s\n' "$*"; }

SUDO=""
if [ "$(id -u)" -ne 0 ]; then SUDO="sudo"; fi

if command -v pacman >/dev/null 2>&1; then
    say "installing packages (pacman)"
    $SUDO pacman -S --needed --noconfirm base-devel git pkgconf qt6-base qt6-declarative qt6-svg qt6-wayland \
        sdl2 sdl2_ttf ffmpeg openssl opus libva libvdpau libpulse alsa-lib libdrm libxkbcommon \
        wayland-protocols expat vulkan-headers
elif command -v apt-get >/dev/null 2>&1; then
    say "installing packages (apt)"
    $SUDO apt-get update
    $SUDO apt-get install -y build-essential git pkg-config libegl1-mesa-dev libgl1-mesa-dev libopus-dev \
        libsdl2-dev libsdl2-ttf-dev libssl-dev libavcodec-dev libavformat-dev libswscale-dev libva-dev \
        libvdpau-dev libvulkan-dev libxkbcommon-dev wayland-protocols libdrm-dev libexpat1-dev qt6-base-dev \
        qt6-base-dev-tools qt6-declarative-dev libqt6svg6-dev qt6-wayland qml6-module-qtquick-controls \
        qml6-module-qtquick-templates qml6-module-qtquick-layouts qml6-module-qtqml-workerscript \
        qml6-module-qtquick-window qml6-module-qtquick
elif command -v dnf >/dev/null 2>&1; then
    say "installing packages (dnf)"
    $SUDO dnf install -y gcc-c++ make git pkgconf openssl-devel SDL2-devel SDL2_ttf-devel ffmpeg-free-devel \
        libva-devel libvdpau-devel opus-devel pulseaudio-libs-devel alsa-lib-devel libdrm-devel expat-devel \
        vulkan-headers qt6-qtbase-devel qt6-qtsvg-devel qt6-qtdeclarative-devel qt6-qtwayland
else
    say "unknown distro: install Qt6 (base, declarative, svg, wayland), SDL2, SDL2_ttf, ffmpeg, openssl, opus, libva, libvdpau dev packages yourself, then re-run"
fi

if [ -d "$SRC/.git" ]; then
    say "updating source"
    git -C "$SRC" pull --ff-only
    git -C "$SRC" submodule update --init --recursive
else
    say "cloning source"
    mkdir -p "$(dirname "$SRC")"
    git clone --recurse-submodules "$REPO" "$SRC"
fi

QMAKE=""
for q in qmake6 /usr/lib/qt6/bin/qmake /usr/lib64/qt6/bin/qmake /usr/lib/x86_64-linux-gnu/qt6/bin/qmake qmake-qt6; do
    if command -v "$q" >/dev/null 2>&1; then QMAKE="$q"; break; fi
done
if [ -z "$QMAKE" ]; then say "qmake for Qt6 not found"; exit 1; fi

say "building with $QMAKE (takes a few minutes)"
mkdir -p "$SRC/build"
cd "$SRC/build"
"$QMAKE" ../moonlight-qt.pro CONFIG+=release
JOBS="$(nproc)"
MEM_GB="$(awk '/MemTotal/ {print int($2/1048576)}' /proc/meminfo)"
MAX_JOBS=$(( MEM_GB / 2 ))
[ "$MAX_JOBS" -lt 1 ] && MAX_JOBS=1
[ "$JOBS" -gt "$MAX_JOBS" ] && JOBS="$MAX_JOBS"
make -j"$JOBS" release

EXE="$(find "$SRC/build/app" -maxdepth 2 -type f -name moonlight -perm -u+x | head -n1)"
if [ -z "$EXE" ]; then say "build finished but binary not found"; exit 1; fi

mkdir -p "$BIN" "$APPS"
ln -sf "$EXE" "$BIN/moonlight-rz"
cat > "$APPS/moonlight-rz.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Moonlight RZ
Comment=Stream your PC desktop
Exec=$BIN/moonlight-rz
Icon=moonlight
Terminal=false
Categories=Game;Network;
EOF

say "installed: run 'moonlight-rz' or open Moonlight RZ from your launcher"
nohup "$BIN/moonlight-rz" >/dev/null 2>&1 &
