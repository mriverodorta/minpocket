#!/bin/sh
# T116: a network diagnostic capture holds no file on Data while it runs (an open writer makes the shutdown's
# read-only remount of Data fail); it is published to Data in one write when it ends, with the recovery lines logged
# during the capture. The first connection after boot records no capture.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
work=$(mktemp -d);trap 'rm -rf "$work"' EXIT
runtime=$work/run;data=$work/Diagnostics;mkdir -p "$runtime" "$data"
# Shorter sample spacing and a fixture Data folder; the function is otherwise production's.
eval "$(sed -n '/^record_network_event()/,/^}/p' "$root/production/network/network-control" |
 sed -e "s#/media/Data/System/Diagnostics#$data#" -e 's/sleep 5$/sleep 1/' -e 's/sleep 10$/sleep 1/')"
eval "$(sed -n '/^log_recovery()/,/^}/p' "$root/production/network/network-control")"
eval "$(sed -n '/^observe_initial_link()/,/^}/p' "$root/production/network/network-control")"
state=$work/state network=$work/network tcp_tables=/dev/null
diagnostic_count=0 last_diagnostic=0 wake_log=
record_network_event wake
test -f "$wake_log"; case "$wake_log" in "$runtime"/network-incident.*) ;; *) exit 1 ;; esac
test -z "$(ls "$data")"                                  # nothing on Data while the capture runs
log_recovery "renewing the address" > /dev/null
sleep 3
published=$(ls "$data")
test "$(printf '%s\n' "$published" | wc -l)" = 1
grep -q 'Network diagnostic (wake)' "$data/$published"
grep -q '15 seconds later' "$data/$published"
grep -q 'Wi-Fi recovery: renewing the address' "$data/$published"
test ! -e "$wake_log"                                    # the RAM copy is removed
log_recovery "after the capture" > /dev/null; test ! -e "$wake_log"   # no stray RAM file afterwards
# The first connection after boot: recovery check only, no capture.
initial_link_pending=1 wifi=1 sleeping=0 recovering=0 ip_pending=0 link_ready=1 recoveries=0
wifi_link_present(){ :; }
schedule_recovery(){ recoveries=$((recoveries+1)); }
before=$(ls "$runtime" "$data" | wc -l)
observe_initial_link > /dev/null
test "$recoveries" = 1; test "$initial_link_pending" = 0; test "$(ls "$runtime" "$data" | wc -l)" = "$before"
echo "Network incident capture: written in RAM, published to Data in one write with its recovery lines; no capture for the first connection."
