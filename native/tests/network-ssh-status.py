#!/usr/bin/env python3
"""Exercise the production SSH reconciliation function with controlled service states."""
from pathlib import Path
import subprocess
source=(Path(__file__).resolve().parents[2]/'production/network/network-control').read_text()
function=source[source.index('reconcile_ssh()\n'):source.index('\nlog_recovery()')]
script='''set -eu
sleeping=0; recovering=0; wifi=1; ssh=1; link_ready=1; ssh_running=0; ssh_pid=; live=0; fail=0; ready=1
is_dropbear(){ test "$live" = 1; }
wifi_ready(){ test "$ready" = 1; }
stop_ssh(){ live=0; ssh_running=0; }
start_ssh(){ if test "$fail" = 1; then ssh_error='SSH could not start: test bind failure'; return 1; fi; live=1; ssh_running=1; ssh_error=; }
'''+function+'''
for state in wifi-off disabled sleep recovering connecting no-link; do
 wifi=1;ssh=1;sleeping=0;recovering=0;link_ready=1;ready=1;live=1;ssh_running=1;ssh_error=old
 case "$state" in wifi-off)wifi=0;;disabled)ssh=0;;sleep)sleeping=1;;recovering)recovering=1;;connecting)ready=0;;no-link)link_ready=0;;esac
 reconcile_ssh
 test "$ssh_running" = 0 && test -z "$ssh_error"
done
wifi=1;ssh=1;sleeping=0;recovering=0;link_ready=1;ready=1;live=0;fail=1
if reconcile_ssh; then exit 1; fi
test "$ssh_error" = 'SSH could not start: test bind failure'
fail=0;reconcile_ssh;test "$ssh_running" = 1 && test -z "$ssh_error"
printf 'SSH status: normal inactive states stay silent; actual start failures remain visible; recovery clears errors.\\n'
'''
subprocess.run(['sh','-c',script],check=True)
