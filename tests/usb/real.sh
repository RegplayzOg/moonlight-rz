#!/usr/bin/env bash
set -u

here=$(cd "$(dirname "$0")" && pwd)
build=$1
bad=0
work=$(mktemp -d /tmp/rzgc-real-XXXXXX)
stick_pid=""
export_pid=""
MARK="rzgc usb test $$"
NEAR=10.77.0.1
FAR=10.77.0.2

pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; bad=$((bad + 1)); }
note() { printf '      %s\n' "$*"; }
check() { local what=$1; shift; if "$@"; then pass "$what"; else fail "$what"; fi; }

clean() {
    umount "$work/disk" 2>/dev/null
    python3 "$here/attach.py" detach 1 2>/dev/null
    [ -n "$export_pid" ] && kill "$export_pid" 2>/dev/null
    sleep 0.5
    python3 "$here/attach.py" detach 0 2>/dev/null
    [ -n "$stick_pid" ] && kill "$stick_pid" 2>/dev/null
    ip netns del rzfar 2>/dev/null
    rm -rf "$work"
}

no_complaints() { ! messages | grep -E "BUG:|WARNING:|Oops|use-after-free|blocked for more"; }
messages() { dmesg | sed -n "/$MARK/,\$p"; }

where_it_waits() {
    local task
    echo "--- where it waits"
    for task in /proc/"$export_pid"/task/*; do
        [ -r "$task/stack" ] && { cat "$task/comm" "$task/stack"; echo; }
    done 2>/dev/null
    echo w > /proc/sysrq-trigger 2>/dev/null
    sleep 0.5
}

finish() {
    if [ "$bad" -ne 0 ]; then
        echo "--- stick"; tail -n 40 "$work/stick.log"
        echo "--- export, all runs"; cat "$work/exports.log" "$work/export.log" | tail -n 40
        echo "--- kernel"; messages | tail -n 250
    fi
    clean
    if [ "$bad" -eq 0 ]; then pass "real Linux USB"; exit 0; fi
    fail "real Linux USB: $bad problems"
    exit 1
}
trap 'fail "stopped early"; finish' INT TERM

until_true() {
    local limit=$1; shift
    local end=$((SECONDS + limit))
    while [ "$SECONDS" -lt "$end" ]; do
        if "$@" >/dev/null 2>&1; then return 0; fi
        sleep 0.1
    done
    "$@" >/dev/null 2>&1
}

disk_of() {
    local found
    found=$(ls -d "/sys/bus/usb/devices/$1/$1:1.0"/host*/target*/*/block/* 2>/dev/null | head -n 1)
    [ -n "$found" ] && [ "$(cat "$found/size")" -gt 0 ] || return 1
    found=$(basename "$found")
    timeout 10 dd if="/dev/$found" of=/dev/null bs=4k count=1 iflag=direct status=none 2>/dev/null && echo "$found"
}

has_disk() { [ -n "$(disk_of "$1")" ]; }
no_disk() { ! ls -d "/sys/bus/usb/devices/$1/$1:1.0"/host* >/dev/null 2>&1; }
count() { grep -c "$2" "$work/$1.log"; }
more_than() { [ "$(count "$1" "$2")" -gt "$3" ]; }
node_of() { printf '/dev/bus/usb/%03d/%03d' "$(cat "/sys/bus/usb/devices/$1/busnum")" "$(cat "/sys/bus/usb/devices/$1/devnum")"; }
busid() { python3 "$here/attach.py" busid "$1"; }
said() { grep -q "$2" "$work/$1.log"; }
free_port() { [ "$(python3 "$here/attach.py" state "$1")" = 4 ]; }
sum() { sha256sum | cut -d ' ' -f 1; }

speed() {
    local start end
    start=$(date +%s%N)
    timeout 90 "$@" 2>"$work/dd.log" || { echo 0; return; }
    end=$(date +%s%N)
    echo $(((end - start) / 1000000))
}

rate() { awk -v kb="$1" -v ms="$2" 'BEGIN { if (ms > 0) printf "%.1f MB/s", kb / 1024 / (ms / 1000); else printf "did not finish" }'; }

start_export() {
    cat "$work/export.log" >> "$work/exports.log"
    : > "$work/export.log"
    ip netns exec rzfar "$build/export" "$(node_of "$first")" "$first" "$FAR" 7002 >> "$work/export.log" 2>&1 &
    export_pid=$!
    until_true 10 said export taken
}

attach_far() {
    python3 "$here/attach.py" "$FAR" 7002 "$first" 1 || return 1
    until_true 20 has_far_disk
}

keep_reading() {
    local end=$((SECONDS + 30))
    while [ "$SECONDS" -lt "$end" ] && timeout 20 dd if="/dev/$far_disk" of=/dev/null bs=1M iflag=direct status=none 2>/dev/null; do :; done
}

has_far_disk() {
    second=$(busid 1)
    [ -n "$second" ] && [ "$second" != 0-0 ] && has_disk "$second"
}

fresh() { echo 3 > /proc/sys/vm/drop_caches; }

compare() {
    fresh
    [ "$(timeout 120 dd if="/dev/$1" bs=1M count="${2:-96}" iflag=direct status=none | sum)" = "$(dd if="$work/image" bs=1M count="${2:-96}" status=none | sum)" ]
}

if command -v gnudd >/dev/null 2>&1; then
    mkdir -p "$work/bin"
    ln -s "$(command -v gnudd)" "$work/bin/dd"
    PATH=$work/bin:$PATH
    hash -r
fi
note "$(dd --version 2>&1 | head -n 1)"
mkdir -p "$work/control" "$work/disk"
: > "$work/stick.log"; : > "$work/export.log"; : > "$work/exports.log"
echo "$MARK" > /dev/kmsg
dd if=/dev/urandom of="$work/image" bs=1M count=96 status=none

ip netns add rzfar
ip link add rznear type veth peer name rzfar0 netns rzfar
ip addr add $NEAR/24 dev rznear
ip link set rznear up
ip -n rzfar addr add $FAR/24 dev rzfar0
ip -n rzfar link set rzfar0 up
ip -n rzfar link set lo up

"$build/stick" 7001 "$work/image" "$work/control" >> "$work/stick.log" 2>&1 &
stick_pid=$!
until_true 5 said stick waiting
if ! python3 "$here/attach.py" 127.0.0.1 7001 1-1 0; then fail "the software stick does not plug in"; finish; fi
first=""
find_first() { first=$(busid 0); [ -n "$first" ] && [ "$first" != 0-0 ] && has_disk "$first"; }
if ! until_true 20 find_first; then fail "Linux does not see the software stick"; finish; fi
near_disk=$(disk_of "$first")
pass "Linux sees the software stick as $first, $near_disk"

"$build/export" list > "$work/list"
note "device list: $(cat "$work/list")"
check "the device list shows it with its size" grep -q "^$first .* storage 100663296 [0-9]* allowed \[Test Software Stick\]" "$work/list"
most=$(cat "/sys/block/$near_disk/queue/max_hw_sectors_kb")
[ "$most" -le 1024 ] || most=1024
check "and the $most KB that this kernel asks for at once" grep -q "^$first .* storage 100663296 $((most * 1024)) allowed" "$work/list"
took=$(speed dd if="/dev/$near_disk" of=/dev/null bs=1M count=64 iflag=direct)
note "straight from the stick: read $(rate 65536 "$took")"
if [ "$took" = 0 ]; then fail "reading straight from the stick"; cat "$work/dd.log"; fi

if [ -x "$build/usbtest" ] && command -v udisksctl >/dev/null 2>&1; then
    cp "$work/image" "$work/spare"
    mkfs.ext4 -q -F "/dev/$near_disk"
    udevadm settle
    mkdir -p /run/media/rzgc-test
    mount "/dev/$near_disk" /run/media/rzgc-test
    (cd /run/media/rzgc-test && exec sleep 60) &
    holder=$!
    sleep 0.3
    told=$(QT_QPA_PLATFORM=offscreen ASAN_OPTIONS=detect_leaks=0 timeout 30 "$build/usbtest" release "$first")
    note "$told"
    check "a stick with an open folder is not taken, and the program is named" [ "$told" = "release: busy sleep" ]
    kill "$holder"; wait "$holder" 2>/dev/null
    told=$(QT_QPA_PLATFORM=offscreen ASAN_OPTIONS=detect_leaks=0 timeout 30 "$build/usbtest" release "$first")
    note "$told"
    check "a mounted stick is unmounted first" [ "$told" = "release: free " ]
    check "nothing is left mounted" bash -c "! grep -q '/dev/$near_disk ' /proc/mounts"
    umount /run/media/rzgc-test 2>/dev/null
    rmdir /run/media/rzgc-test
    dd if="$work/spare" of="/dev/$near_disk" bs=1M oflag=direct status=none
    rm "$work/spare"
else
    note "SKIP  unmounting through UDisks2: not available here"
fi

orders() { "$build/export" orders "$(node_of "$first")"; }
check "every order the engine gives works on the stick itself" orders
check "and the laptop's own driver returns" until_true 15 has_disk "$first"
near_disk=$(disk_of "$first")

busy() {
    local i pids=""
    for i in 0 1 2 3 4 5; do
        if [ $((i % 2)) = 0 ]; then
            timeout 60 dd if="/dev/$far_disk" of=/dev/null bs=64k skip=$((i * 200)) count=160 iflag=direct status=none &
        else
            timeout 60 dd if="$work/new" of="/dev/$far_disk" bs=4k seek=$((i * 2048)) count=1500 oflag=direct status=none &
        fi
        pids="$pids $!"
    done
    for i in $pids; do wait "$i" || return 1; done
}

files() {
    mkfs.ext4 -q -F "/dev/$far_disk" && mount "/dev/$far_disk" "$work/disk" || return 1
    cp "$work/new" "$work/disk/one" && cp -r "$here" "$work/disk/tests" && sync
    umount "$work/disk" || return 1
    timeout 60 e2fsck -fn "/dev/$far_disk" >/dev/null 2>&1 || return 1
    fresh
    mount "/dev/$far_disk" "$work/disk" && cmp "$work/new" "$work/disk/one" && diff -r "$here" "$work/disk/tests"
    local good=$?
    umount "$work/disk"
    return $good
}

one_read() { timeout 30 dd if="/dev/$far_disk" of=/dev/null bs=4k skip="$1" count=1 iflag=direct status=none; }
bad_read() { one_read 4990 && ! one_read 5000 2>/dev/null && one_read 5010; }
cancel() { "$build/export" cancel "$(node_of "$second")" "$work/control/hang"; }

report() {
    fresh
    local read write
    read=$(speed dd if="/dev/$far_disk" of=/dev/null bs=1M count="$1" iflag=direct)
    write=$(speed dd if="$work/new" of="/dev/$far_disk" bs=1M count="$1" oflag=direct)
    printf 'SPEED %-28s read %s, write %s\n' "$2:" "$(rate $(($1 * 1024)) "$read")" "$(rate $(($1 * 1024)) "$write")"
    if [ "$read" = 0 ] || [ "$write" = 0 ]; then fail "reading and writing with $2"; cat "$work/dd.log"; fi
}
pieces() { echo "$1" > "/sys/block/$far_disk/device/max_sectors"; }
delay() {
    tc qdisc replace dev rznear root netem delay "$1ms" limit 20000 && ip netns exec rzfar tc qdisc replace dev rzfar0 root netem delay "$1ms" limit 20000
}

work_far() {
    far_disk=$(disk_of "$second")
    pass "the exported stick shows up as $second, $far_disk"
    check "its configuration was not repeated to the stick" [ "$(count stick configured)" = "$configured" ]
    check "its data is the same, 96 MB" compare "$far_disk"

    timeout 60 dd if="$work/new" of="/dev/$far_disk" bs=1M seek=8 oflag=direct conv=fsync status=none
    check "32 MB written through it reached the stick" cmp -s -n 33554432 -i 0:8388608 "$work/new" "$work/image"
    check "and reads back the same" compare "$far_disk"
    check "six readers and writers at the same time" busy
    check "and the data is still right" compare "$far_disk"
    check "a file system with files on it" files

    echo 40000 > "$work/control/bad"
    fresh
    check "a bad spot gives a read error" bad_read
    rm "$work/control/bad"
    check "and the rest still works" compare "$far_disk" 16

    check "a request to a silent stick can be cancelled" cancel
    check "the stick heard of it" said stick "unlink done"
    if ! until_true 20 has_far_disk; then fail "the disk does not return after that"; where_it_waits; return; fi
    far_disk=$(disk_of "$second")
    check "and the data is right after that" compare "$far_disk" 16

    report 64 "no delay"
    local way usual
    usual=$(cat "/sys/block/$far_disk/device/max_sectors")
    if delay 10; then
        for way in 20 60; do
            delay $((way / 2))
            note "round trip: $(ping -c 3 -i 0.3 -q $FAR | awk -F / 'END { print $5 }') ms"
            pieces "$usual"
            report 6 "$way ms, $((usual / 2)) KB pieces"
            pieces 2048
            report 12 "$way ms, 1 MB pieces"
            pieces "$usual"
            check "the data is right with $way ms" compare "$far_disk" 4
        done
        tc qdisc del dev rznear root
        ip netns exec rzfar tc qdisc del dev rzfar0 root
    else
        note "SKIP  netem is missing, no runs with added delay"
    fi

    configured=$(count stick configured)
    keep_reading &
    reader=$!
    sleep 0.5
    python3 "$here/attach.py" detach 1
    check "cutting the connection while reading ends it cleanly" until_true 8 said export "peer left"
    wait "$reader" 2>/dev/null
    check "the stick gets a clean start before the next connection" more_than stick configured "$configured"
    check "the other side is free again" until_true 10 free_port 1
    configured=$(count stick configured)
    if ! attach_far; then fail "plugging it in again"; where_it_waits; return; fi
    pass "plugging it in again works"
    check "its configuration was not repeated this time either" [ "$(count stick configured)" = "$configured" ]
    far_disk=$(disk_of "$second")
    check "and the data is right" compare "$far_disk"
}

gone() { ! kill -0 "$export_pid" 2>/dev/null; }

pulled_out() {
    local code
    far_disk=$(disk_of "$second")
    keep_reading &
    reader=$!
    sleep 0.5
    python3 "$here/attach.py" detach 0
    if ! until_true 8 gone; then fail "pulling the stick out while reading ends it"; where_it_waits; kill -9 "$export_pid"; fi
    wait "$export_pid"; code=$?; export_pid=""
    check "pulling the stick out while reading ends it and says that the device left" [ "$code" = 3 ]
    wait "$reader" 2>/dev/null
    check "the other side is free again" until_true 15 free_port 1
}

if ! start_export; then fail "the engine cannot take the stick"; finish; fi
note "$(head -n 1 "$work/export.log")"
check "the laptop's own driver let go" no_disk "$first"
dd if=/dev/urandom of="$work/new" bs=1M count=32 status=none
configured=$(count stick configured)
if attach_far; then
    work_far
else
    fail "the exported stick does not show up on the other side"
    where_it_waits
fi

python3 "$here/attach.py" detach 1 2>/dev/null
check "unplugging it there leaves the port free" until_true 10 free_port 1
kill "$export_pid"
if ! until_true 10 gone; then fail "giving it back does not end"; where_it_waits; kill -9 "$export_pid"; fi
wait "$export_pid"; export_pid=""
check "giving it back: the laptop's own driver returns" until_true 15 has_disk "$first"
near_disk=$(disk_of "$first")
check "and reads the same data" compare "$near_disk"

check "taking it once more" start_export
if attach_far; then
    pass "and plugging it in once more"
    pulled_out
else
    fail "and plugging it in once more"
    where_it_waits
fi
note "$(grep 'after' "$work/export.log" | tail -n 1)"
check "nothing was left unfinished" bash -c "! grep -q 'NOT settled' '$work/exports.log' '$work/export.log'"
check "the kernel has nothing to complain about" no_complaints
finish
