#!/usr/bin/env bash
set -u

here=$(cd "$(dirname "$0")" && pwd)
top=$(cd "$here/../.." && pwd)
build=$(mktemp -d /tmp/rzgc-usb-build-XXXXXX)
bad=0
trap 'rm -rf "$build"' EXIT

part() {
    local limit=$1 what=$2
    shift 2
    echo "::group::$what"
    local start=$SECONDS
    timeout --kill-after=15 "$limit" "$@"
    local code=$?
    echo "::endgroup::"
    if [ "$code" = 0 ]; then
        printf 'PASS  %s (%s s)\n' "$what" $((SECONDS - start))
    else
        printf 'FAIL  %s (code %s, %s s)\n' "$what" "$code" $((SECONDS - start))
        bad=$((bad + 1))
    fi
}

packages() {
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    apt-get install -y -qq g++ make pkg-config libssl-dev openssl python3 iproute2 iputils-ping e2fsprogs udisks2 qt6-base-dev >/dev/null
    apt-get install -y -qq gnu-coreutils >/dev/null 2>&1 || true
    apt-get install -y -qq "linux-modules-extra-$(uname -r)" >/dev/null || echo "no extra modules for $(uname -r)"
}

rule() {
    local rule=$top/app/deploy/linux/70-rzgc-usb.rules
    sed -n "/^usb_rule() {/,/^}/p" "$top/install.sh" > "$build/rule.sh"
    bash -c '. "$1"; usb_rule' sh "$build/rule.sh" | diff - "$rule" || return 1
    ! grep -n '#' "$rule" || return 1
    if udevadm verify --help >/dev/null 2>&1; then udevadm verify --no-style "$rule" || return 1; fi
    bash -n "$top/install.sh"
}

compile() {
    local usb=$top/app/backend/usb
    local common="-std=c++17 -Wall -Wextra -Wshadow -I$usb -I$here"
    local engine="$usb/usbengine.cpp $usb/usbpipe.cpp $usb/usbport.cpp $usb/usbscout.cpp $usb/usbshape.cpp $usb/usbwire.cpp"
    g++ -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all $common "$here/checks.cpp" $engine "$usb/usbtls.cpp" -o "$build/checks" -lssl -lcrypto -lpthread &
    local one=$!
    g++ -O2 $common "$here/export.cpp" $engine -o "$build/export" -lpthread &
    local two=$!
    g++ -O2 $common "$here/stick.cpp" "$usb/usbwire.cpp" -o "$build/stick" &
    local three=$!
    wait $one && wait $two && wait $three
}

shares() {
    (cd "$build" && "${QMAKE:-qmake6}" "$here/usb.pro" CONFIG+=release && make -s -j"$(nproc)") || return 1
    mkdir -p "$build/home"
    HOME=$build/home QT_QPA_PLATFORM=offscreen ASAN_OPTIONS=detect_leaks=0 timeout --kill-after=10 120 "$build/usbtest" -maxwarnings 50
}

allow() {
    local stage=$build/stage
    mkdir -p "$stage"
    ASAN_OPTIONS=detect_leaks=0 "$build/usbtest" allow > "$stage/words" || return 1
    local saved=""
    if [ -e /etc/udev/rules.d/70-rzgc-usb.rules ]; then saved=$stage/saved; cp /etc/udev/rules.d/70-rzgc-usb.rules "$saved"; fi
    xargs -0 < "$stage/words" sh -c 'exec "$@"' sh || return 1
    cmp /etc/udev/rules.d/70-rzgc-usb.rules "$top/app/deploy/linux/70-rzgc-usb.rules" || return 1
    [ "$(stat -c '%a %U' /etc/udev/rules.d/70-rzgc-usb.rules)" = "644 root" ] || return 1
    if [ -n "$saved" ]; then cp "$saved" /etc/udev/rules.d/70-rzgc-usb.rules; else rm /etc/udev/rules.d/70-rzgc-usb.rules; fi
}

real() {
    modprobe -a usb-storage sd_mod veth sch_netem 2>/dev/null
    if ! modprobe vhci-hcd; then
        echo "::warning::This kernel has no vhci-hcd, so the engine was not tested with real Linux USB"
        echo "SKIP  real Linux USB"
        return 0
    fi
    bash "$here/real.sh" "$build"
}

export here top build
export -f packages rule compile shares allow real
inside() { part "$1" "$2" bash -c "$3"; }

if [ "$(id -u)" = 0 ] && command -v apt-get >/dev/null 2>&1; then inside 200 "packages" packages; fi
inside 20 "the udev rule is the same everywhere" rule
inside 120 "the engine and its tools build" compile
inside 90 "wire, engine, device list, hostile input" '"$build/checks" 20'
inside 300 "sharing with a fake PC: refusals, drops, eject, phones, shortcuts" shares
if [ "$(id -u)" = 0 ]; then
    inside 30 "the Allow button writes exactly the rule" allow
    inside 240 "real Linux USB" real
else
    echo "SKIP  parts that need root"
fi

if [ "$bad" = 0 ]; then echo "PASS  all USB tests"; else echo "FAIL  $bad parts"; exit 1; fi
