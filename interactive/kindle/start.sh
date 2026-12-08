#!/bin/sh
set -eu
cd "$(dirname "$0")"
if [ -f env.sh ]; then
    set -a
    # shellcheck source=interactive/kindle/env.sh.example
    . ./env.sh
    set +a
fi
: "${CALENDAR_CACHE:=/var/local/kindle-calendar/snapshot.json}"
export CALENDAR_CACHE
umask 077
mkdir -p "$(dirname "$CALENDAR_CACHE")"
if [ -n "${CALENDAR_API_URL:-}" ]; then
    command -v curl >/dev/null
fi

# shellcheck source=interactive/kindle/lifecycle.sh
. ./lifecycle.sh

if ! mkdir "$state"; then
    echo "Calendar already running or recovery outstanding. Run stop.sh." >&2
    exit 1
fi
cleanup() {
    result=$?
    trap - EXIT INT TERM HUP
    finish_calendar_shutdown || exit 1
    exit "$result"
}
trap cleanup EXIT
trap 'exit 0' INT TERM HUP
record_process pid "$$"

for command_line in /proc/[0-9]*/cmdline; do
    if [ -r "$command_line" ] &&
        tr '\000' '\n' < "$command_line" 2>/dev/null |
        grep -qx '/mnt/us/extensions/calendar/bin/fetch_and_display.sh'; then
        echo "Stop the existing PNG dashboard before starting the interactive calendar." >&2
        exit 1
    fi
done

./calendar --probe
keep_calendar_visible
export CALENDAR_SCREENSAVER_INHIBITED=1
gui_status="$(/sbin/initctl status lab126_gui)"
case "$gui_status" in
    *start/running*)
        touch "$state/restore-gui"
        /sbin/initctl stop lab126_gui
        ;;
    *stop/waiting*) ;;
    *) echo "Unexpected lab126_gui status: $gui_status" >&2; exit 1 ;;
esac
supervisor=$$
(
    # Wait until recovery can identify this process before it grabs the touchscreen.
    while [ ! -s "$state/child" ]; do
        [ "$(process_start_time "$supervisor")" = "$(cat "$state/pid-start")" ] || exit 1
        sleep 1
    done
    exec ./calendar --kindle calendar.js
) &
child=$!
record_process child "$child"
wait "$child"
