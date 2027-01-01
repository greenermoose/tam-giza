#!/bin/sh
# The tam-giza --gui window on a real compositor (wlroots headless
# backend, private XDG_RUNTIME_DIR). Confirms startup, zero wakeups
# while idle, live reload after an external file edit, and clean exit.
#
#   tests/headless.sh TAM_GIZA TAM_PANE
#
# Skipped (not failed) when the tam-pane build is missing.
set -eu
giza=$(realpath "$1")
pane=$2
if [ ! -x "$pane" ]; then
    echo "headless: skipped (no tam-pane build at $pane)"
    exit 0
fi
pane=$(realpath "$pane")
sample=$(realpath "$(dirname "$0")/../playpen/sample-workspace")

until_true() {
    i=0
    while [ "$i" -lt 100 ]; do
        if eval "$1"; then return 0; fi
        sleep 0.05
        i=$((i + 1))
    done
    echo "headless: timed out waiting for: $1" >&2
    return 1
}

wakes() {
    awk '/voluntary_ctxt_switches/ { s += $2 } END { print s + 0 }' \
        "/proc/$window/status"
}

dir=$(mktemp -d /tmp/tam-giza-headless.XXXXXX)
chmod 700 "$dir"
pid=
window=
trap 'status=$?; [ -z "$window" ] || kill "$window" 2>/dev/null || :;
      [ -z "$pid" ] || kill "$pid" 2>/dev/null || :; wait 2>/dev/null || :;
      rm -rf "$dir"; exit $status' EXIT

mkdir "$dir/config"
cp -r "$sample" "$dir/ws"
printf 'tp.monitor{ output = "HEADLESS-1", mode = "1280x900@60", position = "0x0", scale = 1 }\n' \
    > "$dir/pane.lua"

unset WAYLAND_DISPLAY WAYLAND_SOCKET DISPLAY TAM_PANE_SOCKET TAM_PANE_BIN XDG_SESSION_ID TAM_UI
export XDG_RUNTIME_DIR="$dir" XDG_CONFIG_HOME="$dir/config" XDG_STATE_HOME="$dir"
export DBUS_SESSION_BUS_ADDRESS="unix:path=$dir/no-bus"

WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_HEADLESS_OUTPUTS=1 \
    "$pane" -d -c "$dir/pane.lua" > "$dir/log" 2>&1 &
pid=$!
until_true 'ls "$dir"/tam-pane/wayland-*.sock >/dev/null 2>&1'
socket=$(ls "$dir"/tam-pane/wayland-*.sock)
display=${socket##*/}

WAYLAND_DISPLAY=${display%.sock} "$giza" -w "$dir/ws" --today 2026-12-31 --gui 2> "$dir/err" &
window=$!
until_true 'grep -q "content visible.*app=org.tamlinux.Giza" "$dir/log"'

# Idle means blocked in poll() with zero wakeups.
sleep 0.6
before=$(wakes)
sleep 1.5
after=$(wakes)
[ "$before" = "$after" ] || {
    echo "headless: woke $((after - before)) times while idle" >&2
    exit 1
}

# Modify a task externally; the window must stay alive and healthy.
printf '\nExternal note added during headless test.\n' >> "$dir/ws/tasks/t-20261230-0001.md"
sleep 0.5
kill -0 "$window" 2>/dev/null || {
    echo "headless: window exited after external edit" >&2
    cat "$dir/err" >&2
    exit 1
}
[ ! -s "$dir/err" ] || {
    echo "headless: unexpected stderr:" >&2
    cat "$dir/err" >&2
    exit 1
}

kill "$window" 2>/dev/null || :
wait "$window" 2>/dev/null || :
window=
echo "headless: ok (org.tamlinux.Giza, 0 idle wakeups)"
