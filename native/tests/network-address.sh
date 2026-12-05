#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
eval "$(sed -n '/^observe_address()/,/^}/p' "$root/production/network/network-control")"
eval "$(sed -n '/^apply_initial_address()/,/^}/p' "$root/production/network/network-control")"
eval "$(sed -n '/^observe_initial_link()/,/^}/p' "$root/production/network/network-control")"
eval "$(sed -n '/^wait_for_network_store()/,/^}/p' "$root/production/network/network-control")"
wifi=1 sleeping=0 recovering=0 ip_pending=0 associated=1 address=0 address_wait_started=0 events=0 recoveries=0 link_ready=0
wifi_associated(){ [ "$associated" = 1 ]; }
wifi_has_address(){ [ "$address" = 1 ]; }
record_network_event(){ case "$1" in address-timeout|initial-connection) :;;*) return 1;;esac; events=$((events+1)); }
log_recovery(){ :; }
schedule_recovery(){ recovering=1; recoveries=$((recoveries+1)); }
observe_address 100; test "$address_wait_started" = 100
observe_address 114; test "$recoveries" = 0
observe_address 115; test "$recoveries" = 1; test "$events" = 1
observe_address 200; test "$recoveries" = 1
recovering=0 address=1; observe_address 201; test "$address_wait_started" = 0
address=0 associated=0; observe_address 300; test "$address_wait_started" = 0
associated=1 wifi=0; observe_address 400; test "$address_wait_started" = 0
wifi=1 sleeping=1; observe_address 500; test "$address_wait_started" = 0
sleeping=0 ip_pending=1; observe_address 600; test "$address_wait_started" = 0
ip_pending=0; observe_address 700; test "$address_wait_started" = 700
address=1; observe_address 701; test "$address_wait_started" = 0
test "$recoveries" = 1
network_settings=$(mktemp -d);trap 'rm -rf "$network_settings"' EXIT
printf '1 192.0.2.10 24 192.0.2.1 0 - -\n' > "$network_settings/network-ip.conf"
applied=0 ip_boot_pending=1 associated=0 address=0
apply_ip_profile(){ test "$1" = "$network_settings/network-ip.conf"; applied=$((applied+1)); }
apply_initial_address; test "$applied" = 0; test "$ip_boot_pending" = 1
associated=1
apply_initial_address; test "$applied" = 1; test "$ip_boot_pending" = 0; test "$address" = 0
apply_initial_address; test "$applied" = 1
initial_link_pending=1 link=0 recovering=0
wifi_link_present(){ [ "$link" = 1 ]; }
observe_initial_link; test "$initial_link_pending" = 1; test "$recoveries" = 1
link=1 sleeping=1; observe_initial_link; test "$initial_link_pending" = 1
sleeping=0; observe_initial_link; test "$initial_link_pending" = 0; test "$recoveries" = 2
observe_initial_link; test "$recoveries" = 2
store_calls=0 store_after=2 sleeps=0 storage_seen=0
network_store_ready(){ store_calls=$((store_calls+1)); [ "$store_calls" -gt "$store_after" ]; }
sleep(){ sleeps=$((sleeps+1)); }
wait_for_network_store; test "$storage_seen" = 1; test "$sleeps" = 2
store_calls=0 store_after=9999 sleeps=0 storage_seen=0
wait_for_network_store; test "$storage_seen" = 0; test "$sleeps" = 100
printf 'Network address watchdog: initial wait, recovery, scanning, off, sleep, manual transaction and successful address passed\n'
