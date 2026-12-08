#!/bin/sh
set -eu
cd "$(dirname "$0")"
# shellcheck source=interactive/kindle/lifecycle.sh
. ./lifecycle.sh

[ -d "$state" ] || exit 0
stop_recorded_process pid 'Calendar supervisor'
finish_calendar_shutdown
