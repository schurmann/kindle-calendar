#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
host="${1:-kindle}"
make kindle
stage="$(ssh -o BatchMode=yes -- "$host" 'set -e
    cd /mnt/us/extensions
    test ! -e interactive-calendar
    mktemp -d .interactive-calendar.XXXXXX')"
case "$stage" in
    .interactive-calendar.[A-Za-z0-9]*) ;;
    *) echo "Unexpected staging directory" >&2; exit 1 ;;
esac
case "$stage" in *[!A-Za-z0-9.-]*) exit 1 ;; esac
tar -cf - -C kindle config.xml menu.json start.sh stop.sh lifecycle.sh launch.sh rollback.sh env.sh.example \
    -C ../build/kindle calendar -C .. calendar.js |
    ssh -o BatchMode=yes -- "$host" "set -e
        cd /mnt/us/extensions
        tar -xf - -C '$stage'
        test -s '$stage/calendar'
        test -s '$stage/calendar.js'
        mkdir .interactive-calendar-install.lock
        trap 'rmdir .interactive-calendar-install.lock' EXIT
        test ! -e interactive-calendar
        mv '$stage' interactive-calendar"
