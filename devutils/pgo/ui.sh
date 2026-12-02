#!/usr/bin/env bash
# drives the browser ui through xdotool for pgo training
# usage: ui.sh <browser> <user-data-dir>
set -uo pipefail

browser="$1"
profile="$2"

"$browser" --user-data-dir="$profile" --no-first-run --ignore-gpu-blocklist \
    ${HELIUM_PGO_NO_SANDBOX:+--no-sandbox} \
    --window-size=1500,1000 about:blank >/dev/null 2>&1 &
pid=$!

# prints a window of this browser that is not in $1, waiting up to $2 seconds
new_window() {
    local window
    for _ in $(seq $((${2:-5} * 10))); do
        kill -0 "$pid" 2>/dev/null || return 1
        window=$(xdotool search --onlyvisible --pid "$pid" | sort | comm -13 <(echo "$1") - | head -1)
        if [ -n "$window" ]; then
            echo "$window"
            return
        fi
        sleep 0.1
    done

    return 1
}

if ! main_window=$(new_window "" 60); then
    echo "the browser showed no window" >&2
    kill "$pid" 2>/dev/null
    exit 1
fi
sleep 3

focus_main() {
    xdotool windowfocus --sync "$main_window"
    sleep 0.5
}

open() {
    xdotool key ctrl+l
    xdotool type --delay 30 "$1"
    xdotool key Return
    sleep "${2:-3}"
}

open_window() {
    local before window
    before=$(xdotool search --onlyvisible --pid "$pid" | sort)
    xdotool key "$1"
    window=$(new_window "$before") || return
    xdotool windowfocus --sync "$window"
    sleep 1
}

new_tab() {
    xdotool key ctrl+t
    sleep 0.5
    open "$@"
}

for _ in 1 2; do
    focus_main
    open en.wikipedia.org/wiki/Main_Page
    new_tab github.com/imputnet/helium
    new_tab news.ycombinator.com

    xdotool key ctrl+t
    xdotool type --delay 60 "wikipedia main"
    sleep 1
    xdotool key Down Down Up Escape Escape
    xdotool type --delay 60 "helium browser"
    sleep 1
    xdotool key Escape Escape ctrl+w

    xdotool key ctrl+Tab ctrl+Tab ctrl+shift+Tab
    sleep 0.5
    xdotool key ctrl+f
    xdotool type --delay 60 "the"
    xdotool key Return Return shift+Return Escape
    xdotool key ctrl+plus ctrl+plus ctrl+minus ctrl+0
    xdotool key End
    sleep 0.5
    xdotool key Home Page_Down Page_Down Page_Up

    xdotool key ctrl+1
    xdotool key ctrl+d
    sleep 1
    xdotool key Escape
    xdotool key alt+f
    sleep 1
    xdotool key Escape

    xdotool key ctrl+w
    sleep 0.5
    xdotool key ctrl+shift+t
    sleep 2

    xdotool windowsize "$main_window" 1100 800
    sleep 1
    xdotool windowsize "$main_window" 1500 1000
    sleep 1

    open_window ctrl+n
    open example.com 2
    xdotool key ctrl+shift+w
    sleep 1

    focus_main
    open_window ctrl+shift+n
    open duckduckgo.com 3
    xdotool key ctrl+shift+w
    sleep 1

    focus_main
    xdotool key ctrl+w ctrl+w

    sleep 1
done

kill -TERM "$pid"
wait "$pid"
