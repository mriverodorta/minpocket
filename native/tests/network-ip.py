#!/usr/bin/env python3
"""Validate the actual shell IP parser and controller rollback cases with synthetic commands."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[2]
helper=(root/'production/network/ip-config').read_text()
functions=helper[helper.index('valid_ip()'):helper.index('case "${1:-}" in')]
with tempfile.TemporaryDirectory(prefix='minpocket-ip-') as tmp:
 path=Path(tmp)/'config'
 cases=[('0 - 24 - 0 - -',True),('1 192.0.2.71 24 192.0.2.1 1 192.0.2.53 -',True),('0 - 24 - 1 192.0.2.53 192.0.2.54',True),('1 192.0.2.71 24 - 0 - -',False),('1 999.0.0.1 24 - 1 192.0.2.53 -',False),('0 - 31 - 0 - -',False),('0 - 24 - 1 127.0.0.1 -',False),('0 - 24 - 1 192.0.2.53 ;id',False),('0 - 24 - 1 019.2.3.4 -',False)]
 for text,valid in cases:
  path.write_text(text+'\n');result=subprocess.run(['sh','-c','set -eu\n'+functions+'\nload "$1"','test',str(path)],capture_output=True)
  assert (result.returncode==0)==valid,(text,result.stderr)
# Execute production controller case arms, retaining actual state transitions.
source=(root/'production/network/network-control').read_text();cases=source[source.index("        'ip apply')"):source.index("        'wifi-sleep on')")]
with tempfile.TemporaryDirectory(prefix='minpocket-ip-state-') as tmp:
 folder=Path(tmp);settings=folder/'settings';runtime=folder/'run';settings.mkdir();runtime.mkdir()
 (settings/'network-ip.conf').write_text('0 - 24 - 0 - -\n');(settings/'network-ip.pending').write_text('1 192.0.2.71 24 192.0.2.1 1 192.0.2.53 -\n')
 cases=cases.replace('/usr/libexec/minpocket-network/ip-config','ip_helper').replace('(sleep 30; printf', '(sleep 0.02; printf')
 script=f'''set -eu
network_settings='{settings}'
runtime='{runtime}'
control='{folder/'timer'}'
ip_pending=0;ip_generation=0;fail=0;applies=0
ip_helper() {{ if [ "$1" = apply ]; then applies=$((applies+1));test "$fail" = 0;else return 0;fi; }}
apply_request() {{ request=$1;case "$request" in
{cases}
*) exit 2;;esac; }}
apply_request 'ip apply'
test "$ip_pending" = 1 && test -f "$runtime/network-ip-pending"
cmp "$network_settings/network-ip.conf" "$runtime/network-ip.previous"
apply_request 'ip rollback 0'
test "$ip_pending" = 1
apply_request 'ip rollback 1'
test "$ip_pending" = 0 && test ! -f "$runtime/network-ip-pending"
printf '1 192.0.2.71 24 192.0.2.1 1 192.0.2.53 -\\n' > "$network_settings/network-ip.pending"
apply_request 'ip apply'
apply_request 'ip keep'
test "$ip_pending" = 0 && test ! -f "$runtime/network-ip-pending"
grep -q '^1 ' "$network_settings/network-ip.conf"
apply_request 'ip rollback 2'
grep -q '^1 ' "$network_settings/network-ip.conf"
printf '0 - 24 - 0 - -\\n' > "$network_settings/network-ip.pending"
fail=1
apply_request 'ip apply'
test "$ip_pending" = 0 && test ! -f "$runtime/network-ip-pending"
grep -q '^failed' "$runtime/network-ip-result"
wait
'''
 result=subprocess.run(['sh','-c',script],capture_output=True);assert not result.returncode,result.stderr
print('Network IP: production parser validation, independent rollback, stale timer rejection, confirm persistence, cancel and apply failure restoration passed.')
