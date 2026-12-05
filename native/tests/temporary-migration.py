#!/usr/bin/env python3
"""Full Appctl synthetic scratch migration, with real cp and no real mounts."""
from pathlib import Path
import hashlib
import json
import os
import re
import resource
import shutil
import subprocess
import sys
import tempfile
import time

REPO=Path(__file__).resolve().parents[2]
OUT=Path(sys.argv[1]).resolve()
OUT.mkdir(parents=True,exist_ok=True)
assert os.geteuid()==0
HOST=Path(os.environ.get('MP_BUILDROOT_HOST','/work/output/host'))
SYSROOT=HOST/'aarch64-buildroot-linux-musl/sysroot'
WORK=Path(tempfile.mkdtemp(prefix='mp-s17-',dir='/tmp'))
ATTEMPT=OUT/('attempt-'+str(time.time_ns()))
ATTEMPT.mkdir()
STORE,DATA=WORK/'store',WORK/'data'
rows=[]
payload=bytes(range(256))*4+b'\x00\r\n\xff'

def report(passed=False,error=None):
    (ATTEMPT/'report.json').write_text(json.dumps(dict(passed=passed,error=error,cases=rows,
        synthetic_only=True,real_cp=True,real_directory_operations=True,
        fake_bind_mounts=True,fake_mount_table_and_alias_stat=True,
        no_real_global_tmp_mount=True,ASAN_UBSAN=False,no_device_or_speed_claim=True),indent=2)+'\n')

def prepare(case,mode):
    for path in [STORE,DATA,WORK/'other']:
        if path.exists(): shutil.rmtree(path)
        path.mkdir(mode=0o755)
    for path in [WORK/'copy-called',WORK/'sync-called']:
        path.unlink(missing_ok=True)
    source=DATA/'tmp'
    source.mkdir()
    nonempty=case in ['nonempty','wait-interrupt','copy-fail','sync-fail','mount-fail','data-bind-fail','mounted-repeat','mounted-wrong']
    if nonempty:
        (source/'sentinel').write_bytes(payload)
        (source/'.hidden').write_bytes(b'hidden')
        (source/'\n').write_bytes(b'newline name')
    if case=='raced-nonempty' and not mode:
        (source/'raced').write_bytes(b'x')
    if case=='source-symlink':
        source.rmdir()
        target=WORK/'other'
        (target/'sentinel').write_bytes(payload)
        source.symlink_to(target,target_is_directory=True)
    if case=='mounted-wrong':
        (STORE/'tmp').mkdir()
        (STORE/'tmp/untouched').write_bytes(payload)
    script='''#!/bin/sh
set -eu
printf x >> "$MP_TMP_FIXTURE_CALL"
if [ "${MP_TMP_FIXTURE_FAIL_COPY:-0}" = 1 ]; then exit 7; fi
test "$1" = cp
shift
exec /bin/cp "$@"
'''
    (WORK/'copy.sh').write_text(script)
    (WORK/'copy.sh').chmod(0o755)
    return source

try:
    for diagnostic,mode in [(d,1) for d in [0,1]]:  # MP_TMP_EMPTY_MIGRATION is always on (flag removed 2026-12-01)
        binary=ATTEMPT/f'migration-d{diagnostic}-m{mode}'
        sources=['native/tests/temporary-migration.c','native/sdk/startup-cache.c','native/apps/platform/platform-common.c','native/apps/platform/platform-libs.c']
        command=[str(HOST/'bin/aarch64-buildroot-linux-musl-gcc'),'-O1','-g','-Wall','-Wextra','-Werror',
            '-Wno-misleading-indentation','-ffunction-sections','-fdata-sections',
            f'-DMP_STARTUP_DIAGNOSTICS={diagnostic}',
            '-DMP_TMP_FIXTURE_WORK='+json.dumps(str(WORK)),'-DMP_TMP_FIXTURE_DATA='+json.dumps(str(DATA)),
            '-DMP_TMP_FIXTURE_STORE='+json.dumps(str(STORE)),'-I'+str(REPO/'native'),
            *[str(REPO/p) for p in sources],'-o',str(binary),'-Wl,--gc-sections','-ljson-c']
        (ATTEMPT/f'build-d{diagnostic}-m{mode}.json').write_text(json.dumps(command,indent=2)+'\n')
        with (ATTEMPT/f'build-d{diagnostic}-m{mode}.log').open('wb') as log:
            subprocess.run(command,stdout=log,stderr=subprocess.STDOUT,check=True)
        for case in ['empty','nonempty','wait-interrupt','raced-nonempty','rmdir-error','mounted-repeat','copy-fail',
                     'sync-fail','mount-fail','data-bind-fail','mounted-wrong','source-symlink']:
            source=prepare(case,mode)
            env=dict(os.environ,MP_TMP_FIXTURE_CALL=str(WORK/'copy-called'),
                     MP_TMP_FIXTURE_FAIL_COPY='1' if case=='copy-fail' else '0')
            result=subprocess.run([str(SYSROOT/'lib/ld-musl-aarch64.so.1'),'--library-path',
                str(SYSROOT/'usr/lib')+':'+str(SYSROOT/'lib'),str(binary),case],env=env,capture_output=True,timeout=6)
            record=dict(diagnostic=diagnostic,mode=mode,case=case,returncode=result.returncode,
                        stdout=result.stdout.decode(errors='replace'),stderr=result.stderr.decode(errors='replace'),
                        copy_calls=(WORK/'copy-called').stat().st_size if (WORK/'copy-called').exists() else 0,
                        sync_calls=(WORK/'sync-called').stat().st_size if (WORK/'sync-called').exists() else 0)
            rows.append(record)
            failure=case in ['copy-fail','sync-fail','mount-fail','data-bind-fail','mounted-wrong','source-symlink']
            assert result.returncode==(1 if failure else 0),record
            expected_empty=case=='empty' and mode==1
            if not failure:
                assert record['copy_calls']==(0 if expected_empty else 1),record
                assert record['sync_calls']==(0 if expected_empty else 1),record
                match=re.search(r'fds_before=(\d+) fds_after=(\d+) no_child=1',record['stdout'])
                assert match and match[1]==match[2],record
                if case=='wait-interrupt': assert 'wait_interrupted=1' in record['stdout']
                if case in ['nonempty','mounted-repeat']:
                    assert (STORE/'tmp/sentinel').read_bytes()==payload
                    assert (STORE/'tmp/.hidden').read_bytes()==b'hidden'
                    assert (STORE/'tmp/\n').read_bytes()==b'newline name'
                if case=='raced-nonempty': assert (STORE/'tmp/raced').read_bytes()==b'x'
            elif case in ['copy-fail','sync-fail','mount-fail','mounted-wrong']:
                assert (source/'sentinel').read_bytes()==payload
            elif case=='source-symlink':
                assert source.is_symlink() and (WORK/'other/sentinel').read_bytes()==payload
            elif case=='data-bind-fail':
                assert (STORE/'tmp/sentinel').read_bytes()==payload
            if diagnostic:
                pid=re.search(r'pid=(\d+)',record['stdout'])
                assert pid,record
                phases=Path('/run/minpocket-startup-phases').read_text()
                own=[line for line in phases.splitlines() if len(line.split())>2 and line.split()[1]==pid[1]]
                (ATTEMPT/f'phases-d{diagnostic}-m{mode}-{case}.txt').write_text('\n'.join(own)+'\n')
                usage=[line for line in own if ' tmp_copy_usage ' in line]
                if record['copy_calls']:
                    assert len(usage)==1,record
                    assert re.search(r'user_us=\d+ system_us=\d+ maxrss_kib=\d+',usage[0]),usage
                else:
                    assert not usage,record
            report()
    report(True)
    (ATTEMPT/'hashes.json').write_text(json.dumps({p:hashlib.sha256((REPO/p).read_bytes()).hexdigest()
        for p in sources+['native/apps/platform/appctl.c','native/apps/platform/temporary-source.h','native/tests/temporary-migration.py']},indent=2)+'\n')
    (OUT/'latest.json').write_text(json.dumps(dict(passed=True,attempt=ATTEMPT.name),indent=2)+'\n')
    print('Full synthetic Appctl copy/durability/bind/error/repeat/source-preservation controls passed.')
except BaseException as error:
    report(False,repr(error))
    shutil.copytree(WORK,ATTEMPT/'failed-input',symlinks=True)
    raise
finally:
    shutil.rmtree(WORK)
