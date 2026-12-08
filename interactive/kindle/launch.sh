#!/bin/sh
cd /mnt/us/extensions/interactive-calendar || exit 1
/usr/bin/setsid /mnt/us/extensions/interactive-calendar/start.sh </dev/null >/tmp/interactive-calendar.log 2>&1 &
