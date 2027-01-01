#!/usr/bin/env bash
set -euo pipefail

REPO="https://github.com/RegplayzOg/rzgc.git"
RELEASE="https://github.com/RegplayzOg/rzgc/releases/latest/download"
PACKAGE="rzgc-arch-x86_64.tar.gz"
SRC="${XDG_DATA_HOME:-$HOME/.local/share}/rzgc"
PREBUILT="${XDG_DATA_HOME:-$HOME/.local/share}/rzgc-app"
BIN="$HOME/.local/bin"
APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
OLD="${XDG_DATA_HOME:-$HOME/.local/share}/moonlight-rz"
ICONS="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/scalable/apps"

say() { printf '\033[1;35m[rzgc]\033[0m %s\n' "$*"; }

SUDO=""
if [ "$(id -u)" -ne 0 ]; then SUDO="sudo"; fi

INTEL_GPU=""
for vendor in /sys/class/drm/card*/device/vendor; do
    if [ -r "$vendor" ] && [ "$(cat "$vendor")" = "0x8086" ]; then INTEL_GPU=1; fi
done

pacman_missing() { pacman -T "$@" || true; }

outdated() {
    say "could not install: $*"
    say "the package list is probably out of date: run 'sudo pacman -Syu', then run this again"
    exit 1
}

player_missing() { say "warning: could not install the video player parts, so videos open in your default program"; }

driver_missing() { say "warning: could not install the Intel video driver ($1), so video may decode in software"; }

ensure_packages() {
    local missing
    missing="$(pacman_missing "$@")"
    if [ -n "$missing" ]; then
        say "installing" $missing
        $SUDO pacman -S --needed --noconfirm $missing || outdated $missing
    fi
}

runs() {
    QT_QPA_PLATFORM=offscreen SDL_VIDEODRIVER=dummy LD_BIND_NOW=1 timeout 60 "$1" --version </dev/null >/dev/null 2>&1
}

usb_rule() {
    cat <<'EOF'
ACTION=="remove", GOTO="rzgc_usb_end"
SUBSYSTEM!="usb", GOTO="rzgc_usb_end"
ENV{DEVTYPE}!="usb_device", GOTO="rzgc_usb_end"
ATTR{removable}=="fixed", GOTO="rzgc_usb_end"
ENV{ID_USB_INTERFACES}=="*:0301??:*", GOTO="rzgc_usb_end"
ENV{ID_USB_INTERFACES}=="*:0806??:*", TAG+="uaccess"
ENV{ID_USB_INTERFACES}=="*:0601??:*", TAG+="uaccess"
ENV{ID_USB_INTERFACES}=="*:ff42??:*", TAG+="uaccess"
ENV{ID_USB_INTERFACES}=="*:ffff00:*", ATTR{idVendor}=="04e8|0502|0bb4|0fce|1004|109b|12d1|18d1|1bbb|1ebf|22b8|22d9|2717|2a45|2a47|2a70|2ae5|2d95|2e04|339b|0421", TAG+="uaccess"
LABEL="rzgc_usb_end"
EOF
}

allow_usb() {
    local file=/etc/udev/rules.d/70-rzgc-usb.rules
    command -v udevadm >/dev/null 2>&1 || return 0
    if [ "$(cat "$file" 2>/dev/null)" = "$(usb_rule)" ]; then return 0; fi
    say "letting apps use USB sticks and phones, for the USB devices page"
    if ! usb_rule | $SUDO install -D -m 644 /dev/stdin "$file"; then
        say "could not set this up"
        return 1
    fi
    $SUDO udevadm control --reload || true
    $SUDO udevadm trigger --action=change --subsystem-match=usb --property-match=DEVTYPE=usb_device || true
}

if [ "${1:-}" = "usb" ]; then
    allow_usb
    say "done: unplug the USB stick or phone and plug it in again"
    exit 0
fi

TMP=""
cleanup() { if [ -n "$TMP" ]; then rm -rf "$TMP"; fi; }
trap cleanup EXIT

fetch_prebuilt() {
    command -v pacman >/dev/null 2>&1 && [ "$(uname -m)" = "x86_64" ] && [ -z "${RZGC_SOURCE:-}" ] || return 1
    mkdir -p "$(dirname "$PREBUILT")"
    TMP="$(mktemp -d "$PREBUILT.XXXXXX")" || { TMP=""; return 1; }
    say "downloading the ready-made build"
    curl -fsSL --retry 3 -o "$TMP/$PACKAGE" "$RELEASE/$PACKAGE" || { say "no ready-made build could be downloaded"; return 1; }
    curl -fsSL --retry 3 -o "$TMP/$PACKAGE.sha256" "$RELEASE/$PACKAGE.sha256" || { say "no checksum could be downloaded"; return 1; }
    (cd "$TMP" && sha256sum -c --status "$PACKAGE.sha256") || { say "the download is damaged"; return 1; }
    mkdir "$TMP/app"
    tar -xzf "$TMP/$PACKAGE" -C "$TMP/app" || { say "the download could not be unpacked"; return 1; }
    if ! runs "$TMP/app/rzgc"; then
        say "the ready-made build needs newer system packages than this machine has"
        say "to use it, stop this with Ctrl+C, run 'sudo pacman -Syu', then run this again"
        return 1
    fi
    rm -rf "$PREBUILT.old"
    if [ -d "$PREBUILT" ]; then mv "$PREBUILT" "$PREBUILT.old" || return 1; fi
    if ! mv "$TMP/app" "$PREBUILT"; then
        if [ -d "$PREBUILT.old" ]; then mv "$PREBUILT.old" "$PREBUILT"; fi
        return 1
    fi
    rm -rf "$PREBUILT.old"
}

if command -v pacman >/dev/null 2>&1; then
    say "checking packages (pacman)"
    ensure_packages curl qt6-base qt6-declarative qt6-svg qt6-wayland qt6-multimedia qt6-multimedia-ffmpeg \
        qt6-imageformats sdl2 sdl2_ttf ffmpeg openssl opus libva libvdpau libpulse alsa-lib libdrm \
        libxkbcommon expat wl-clipboard
    if [ -n "$INTEL_GPU" ] && [ -n "$(pacman_missing intel-media-driver libva-utils)" ]; then
        say "installing Intel video driver"
        $SUDO pacman -S --needed --noconfirm intel-media-driver libva-utils || driver_missing intel-media-driver
    fi
elif command -v apt-get >/dev/null 2>&1; then
    say "installing packages (apt)"
    $SUDO apt-get update
    $SUDO apt-get install -y build-essential git pkg-config libegl1-mesa-dev libgl1-mesa-dev libopus-dev \
        libsdl2-dev libsdl2-ttf-dev libssl-dev libavcodec-dev libavformat-dev libswscale-dev libva-dev \
        libvdpau-dev libvulkan-dev libxkbcommon-dev wayland-protocols libdrm-dev libexpat1-dev qt6-base-dev \
        qt6-base-dev-tools qt6-declarative-dev libqt6svg6-dev qt6-wayland qml6-module-qtquick-controls \
        qml6-module-qtquick-templates qml6-module-qtquick-layouts qml6-module-qtqml-workerscript \
        qml6-module-qtquick-window qml6-module-qtquick wl-clipboard
    $SUDO apt-get install -y qt6-multimedia-dev qml6-module-qtmultimedia qml6-module-qtquick-dialogs \
        qt6-image-formats-plugins gstreamer1.0-plugins-good gstreamer1.0-libav || player_missing
    if [ -n "$INTEL_GPU" ]; then
        say "installing Intel video driver"
        $SUDO apt-get install -y intel-media-va-driver vainfo || driver_missing intel-media-va-driver
    fi
elif command -v dnf >/dev/null 2>&1; then
    say "installing packages (dnf)"
    $SUDO dnf install -y gcc-c++ make git pkgconf openssl-devel SDL2-devel SDL2_ttf-devel ffmpeg-free-devel \
        libva-devel libvdpau-devel opus-devel pulseaudio-libs-devel alsa-lib-devel libdrm-devel expat-devel \
        vulkan-headers qt6-qtbase-devel qt6-qtsvg-devel qt6-qtdeclarative-devel qt6-qtwayland wl-clipboard
    $SUDO dnf install -y qt6-qtmultimedia-devel qt6-qtimageformats || player_missing
    if [ -n "$INTEL_GPU" ]; then
        say "installing Intel video driver"
        $SUDO dnf install -y libva-utils || say "warning: could not install libva-utils"
        $SUDO dnf install -y intel-media-driver || driver_missing "intel-media-driver, from RPM Fusion"
    fi
else
    say "unknown distro: install Qt6 (base, declarative, svg, wayland, multimedia, imageformats), SDL2, SDL2_ttf, ffmpeg, openssl, opus, libva, libvdpau dev packages and wl-clipboard yourself, then re-run"
fi

if [ -n "$INTEL_GPU" ] && command -v vainfo >/dev/null 2>&1; then
    VA_REPORT="$(vainfo --display drm 2>&1 || true)"
    case "$VA_REPORT" in
        *VAEntrypointVLD*) say "hardware video decoding is available" ;;
        *) say "warning: vainfo found no hardware video decoder, so video may decode in software" ;;
    esac
fi

build_from_source() {
    if command -v pacman >/dev/null 2>&1; then ensure_packages base-devel git pkgconf wayland-protocols vulkan-headers; fi
    if [ -d "$OLD/.git" ] && [ ! -e "$SRC" ]; then
        mv "$OLD" "$SRC"
        git -C "$SRC" remote set-url origin "$REPO"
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
    ICON="$SRC/app/res/moonlight.svg"
}

if fetch_prebuilt; then
    EXE="$PREBUILT/rzgc"
    ICON="$PREBUILT/rzgc.svg"
else
    say "building from source instead"
    build_from_source
fi

mkdir -p "$BIN" "$APPS" "$ICONS"
ln -sf "$EXE" "$BIN/rzgc"
cp -f "$ICON" "$ICONS/rzgc.svg"
cat > "$APPS/rzgc.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=rzgc
Comment=Stream your PC desktop
Exec=$BIN/rzgc
Icon=rzgc
StartupWMClass=com.moonlight_stream.Moonlight
Terminal=false
Categories=Game;Network;
EOF

if [ -e "$BIN/moonlight-rz" ] || [ -L "$BIN/moonlight-rz" ]; then
    ln -sf "$BIN/rzgc" "$BIN/moonlight-rz"
fi
rm -rf "$OLD-app" "$OLD-app.old"
rm -f "$APPS/moonlight-rz.desktop" "$ICONS/moonlight-rz.svg"

say "installed: run 'rzgc' or open rzgc from your launcher"
nohup "$BIN/rzgc" </dev/null >/dev/null 2>&1 &
