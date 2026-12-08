#!/bin/sh
# Shared supervisor and recovery operations.

state=/var/run/kindle-calendar-interactive

process_start_time() (
    case "$1" in ''|*[!0-9]*) exit 1 ;; esac
    [ "$1" -gt 1 ] || exit 1
    IFS= read -r stat < "/proc/$1/stat" || exit 1
    # Fields after (comm) contain the state at field 3 and start time at field 22.
    # shellcheck disable=SC2086
    set -- ${stat##*) }
    case "${1:-}" in ''|Z|X|x) exit 1 ;; esac
    [ -n "${20:-}" ] || exit 1
    printf '%s\n' "${20}"
) 2>/dev/null

record_process() (
    started=$(process_start_time "$2") || exit 1
    printf '%s\n' "$started" > "$state/$1-start"
    printf '%s\n' "$2" > "$state/$1"
)

stop_recorded_process() (
    pid=$(cat "$state/$1" 2>/dev/null) || exit 0
    current=$(process_start_time "$pid") || exit 0
    if ! started=$(cat "$state/$1-start" 2>/dev/null) || [ -z "$started" ]; then
        echo "$2 identity could not be verified. Recovery state retained." >&2
        exit 1
    fi
    [ "$current" = "$started" ] || exit 0

    # Process start time survives exec and atomic replacement of the executable.
    kill -TERM "$pid" 2>/dev/null || true
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        [ "$(process_start_time "$pid")" = "$started" ] || exit 0
        sleep 1
    done
    if [ "$(process_start_time "$pid")" = "$started" ]; then
        echo "$2 is still shutting down. Recovery state retained." >&2
        exit 1
    fi
)

keep_calendar_visible() (
    previous=$(/usr/bin/lipc-get-prop com.lab126.powerd preventScreenSaver) || exit 1
    case "$previous" in
        0) ;;
        1) exit 0 ;;
        *) echo "Unexpected Kindle screensaver setting." >&2; exit 1 ;;
    esac
    printf '%s\n' "$previous" > "$state/restore-screensaver"
    /usr/bin/lipc-set-prop com.lab126.powerd preventScreenSaver 1
)

restore_screensaver() (
    [ -f "$state/restore-screensaver" ] || exit 0
    previous=$(cat "$state/restore-screensaver") || exit 1
    if ! /usr/bin/lipc-set-prop com.lab126.powerd preventScreenSaver "$previous"; then
        echo "Could not restore the screensaver. Run stop.sh to retry." >&2
        exit 1
    fi
    rm -f "$state/restore-screensaver"
)

finish_calendar_shutdown() {
    stop_recorded_process child 'Calendar application' || return 1
    [ -d "$state" ] || return 0
    restore_screensaver || return 1
    if [ -f "$state/restore-gui" ]; then
        if ! /sbin/initctl status lab126_gui | grep -q 'start/running' &&
            ! /sbin/initctl start lab126_gui; then
            echo "Could not restore lab126_gui. Run stop.sh to retry." >&2
            return 1
        fi
        rm -f "$state/restore-gui"
    fi
    rm -f "$state/pid" "$state/pid-start" "$state/child" "$state/child-start"
    rmdir "$state"
}
