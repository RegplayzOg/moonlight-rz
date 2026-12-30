#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
ENET="$ROOT/moonlight-common-c/moonlight-common-c/enet"
OUT="$(mktemp -d)"
SOURCES=("$ROOT/tests/drop/drop.c")
for name in callbacks compress host list packet peer protocol unix; do SOURCES+=("$ENET/$name.c"); done
FLAGS=(-O1 -w -I"$ENET/include" -DHAS_SOCKLEN_T)
gcc "${FLAGS[@]}" -o "$OUT/before" "${SOURCES[@]}"
gcc "${FLAGS[@]}" -Dsendmsg=keep_sendmsg -o "$OUT/after" "${SOURCES[@]}" "$ROOT/moonlight-common-c/hold_on.c"

world() {
    local id="$1" program="$2" local_ip="$3" how="$4" gap="$5"
    local host="h$id" client="c$id"
    ip netns add "$host"
    ip netns add "$client"
    ip link add "v$id" netns "$host" type veth peer name "w$id" netns "$client"
    ip -n "$host" addr add 10.77.0.1/24 dev "v$id"
    ip -n "$client" addr add 10.77.0.2/24 dev "w$id"
    ip -n "$host" link set lo up
    ip -n "$client" link set lo up
    ip -n "$host" link set "v$id" up
    ip -n "$client" link set "w$id" up
    ip netns exec "$host" "$OUT/after" serve 10.77.0.1 &
    local server=$!
    sleep 0.5
    ip netns exec "$client" "$OUT/$program" stream 10.77.0.1 "$local_ip" 9 > "$OUT/$id.txt" &
    local stream=$!
    sleep 2
    if [ "$how" = address ]; then
        ip -n "$client" addr del 10.77.0.2/24 dev "w$id"
        sleep "$gap"
        ip -n "$client" addr add 10.77.0.2/24 dev "w$id"
    else
        ip -n "$client" link set "w$id" down
        sleep "$gap"
        ip -n "$client" link set "w$id" up
    fi
    local code=0
    wait "$stream" || code=$?
    kill "$server" 2>/dev/null || true
    ip netns del "$client"
    ip netns del "$host"
    echo "$code" > "$OUT/$id.code"
}

pids=()
n=0
names=()
for program in before after; do
    for local_ip in 10.77.0.2 any; do
        for case in "address 0.8" "address 4" "link 0.8" "link 4"; do
            n=$((n + 1))
            names+=("$program|bound to $local_ip|$case")
            world "$n" "$program" "$local_ip" $case &
            pids+=($!)
        done
    done
done
wait "${pids[@]}" || true

bad=0
for i in $(seq 1 "$n"); do
    IFS='|' read -r program bind case <<< "${names[$((i - 1))]}"
    code="$(cat "$OUT/$i.code" 2>/dev/null || echo none)"
    printf '%-7s %-20s %-12s %s\n' "$program" "$bind" "$case" "$(cat "$OUT/$i.txt" 2>/dev/null)"
    if [ "$program" = after ] && [ "$code" != 0 ]; then bad=1; fi
done
rm -rf "$OUT"
exit "$bad"
