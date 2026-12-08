#!/bin/sh
set -eu
cd /mnt/us/extensions/interactive-calendar
./stop.sh
if [ -f config.xml ]; then
    mv config.xml config.xml.disabled
fi
