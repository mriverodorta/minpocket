#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
eval "$(sed -n '/^start_ssh()/,/^}/p' "$root/production/network/network-control")"
runtime=$(mktemp -d);trap 'rm -rf "$runtime"' EXIT
tcp_tables=/dev/null
# Simulate delayed process readiness without actual network listeners.
dropbear(){ :; }
sleep(){ :; }
awk(){ [ "$socket_ready" = 1 ]; }
is_dropbear(){ checks=$((checks+1)); [ "$checks" -ge "$ready_after" ]; }
kill(){ killed=$1; }
wait(){ waited=$1; }
# No host key: SSH stays off with a clear error and starts nothing.
host_key= checks=0 ssh_running=1 ssh_error=
if start_ssh; then exit 1;fi
test "$checks" = 0;test "$ssh_running" = 0;test -z "$ssh_pid";test "$ssh_error" = 'SSH has no host key on this system.'
host_key=$runtime/hostkey;: > "$host_key"
checks=0 ready_after=3 socket_ready=1 killed= waited= ssh_running=0 ssh_error=old
start_ssh
test "$checks" = 3;test "$ssh_running" = 1;test -n "$ssh_pid";test -z "$ssh_error";test -z "$killed"
checks=0 ready_after=1 socket_ready=0 killed= waited=
if start_ssh; then exit 1;fi
test "$checks" = 10;test "$ssh_running" = 0;test -z "$ssh_pid";test -n "$ssh_error"
test -n "$killed";test "$killed" = "$waited"
printf 'SSH startup: missing host key refused; delayed readiness succeeds; timeout terminates and reaps its owned candidate\n'
