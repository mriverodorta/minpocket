"""Package the standalone MP1 graphics runtime; never put Mali in the boot FIT.

Usage: package-graphics.py QUALIFIED_LIB_DIR WORKER LICENSE_DIR OUTPUT.runtime
The caller supplies the board-qualified userspace libraries and their licenses.
Release 1.1.3-r1 uses the GLES-only g29p1 libmali (EGL/GBM/GLES), the same driver as RetroArch.
Release 1.2.0-r1 (T023) no longer carries glibc: the loader, libc, libm, libdl, libpthread, libstdc++ and libgcc_s
come from the shared `glibc` runtime mounted at /usr/lib/glibc (production/glibc_runtime.py,
native/GLIBC-RUNTIME.md). The package keeps libmali, its libdrm and the compositor, and requires glibc ABI 1.
Release 1.2.1-r1 drops the LZ4 driver capsule (lib/libmali.so.1.mpsc, 11.9 MB) that 1.1.4-r1 added: the driver comes
from the cache slot, or else the installed lib/libmali.so.1 (native/graphics/driver.h).
"""
from pathlib import Path
import hashlib,json,re,stat,subprocess,sys,zipfile
sys.path.insert(0,str(Path(__file__).resolve().parent))
import glibc_runtime as G
libs,worker,licenses,out=map(Path,sys.argv[1:5]);RELEASE='1.3.0-r3'
assert worker.read_bytes()[:6]==b'\x7fELF\x02\x01'
files={'bin/minpocket-gpu-compositor':worker};pending=[worker];seen=set()
def needed(p):return re.findall(r'\(NEEDED\).*?\[([^]]+)\]',subprocess.check_output(['readelf','-d',str(p)],text=True))
while pending:
 p=pending.pop()
 for name in needed(p):
  if name in seen:continue
  assert re.fullmatch(r'[a-zA-Z0-9_.+-]+',name);seen.add(name)
  if name in G.LIBRARIES:continue  # the shared glibc runtime provides it
  source=libs/name;assert source.is_file(),name
  files['lib/'+name]=source;pending.append(source)
assert seen&set(G.LIBRARIES),'The compositor closure should need glibc'
for f in licenses.iterdir():
 if f.is_file() and f.name not in G.LICENSES:files['licenses/'+f.name]=f
assert not any(Path(n).name in G.LIBRARIES for n in files),'glibc must not be packaged twice'
assert any('Mali' in n for n in files),'Keep the qualified Mali license'
manifest={'format':1,'id':'minpocket-graphics','abi':1,'release':RELEASE,'requires':{'base':1,G.ID:1},'commands':{},'libraries':sorted(n for n in files if n.startswith('lib/'))}
with zipfile.ZipFile(out,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
 for name,p in sorted(files.items()):
  info=zipfile.ZipInfo(name,(2026,1,1,0,0,0));info.create_system=3;info.compress_type=zipfile.ZIP_DEFLATED;info.external_attr=(stat.S_IFREG|(0o755 if name.startswith('bin/') else 0o644))<<16;z.writestr(info,p.read_bytes())
 info=zipfile.ZipInfo('runtime.json',(2026,1,1,0,0,0));info.create_system=3;info.compress_type=zipfile.ZIP_DEFLATED;info.external_attr=(stat.S_IFREG|0o644)<<16;z.writestr(info,json.dumps(manifest,indent=2)+'\n')
record={'release':manifest['release'],'sha256':hashlib.sha256(out.read_bytes()).hexdigest(),'bytes':out.stat().st_size,'files':{n:hashlib.sha256(p.read_bytes()).hexdigest() for n,p in files.items()},'boot_delivery':'Separate runtime installed into application storage; never included in first-frame archive or8MiB late slot'}
out.with_suffix('.json').write_text(json.dumps(record,indent=2)+'\n');print(json.dumps({'bytes':record['bytes'],'sha256':record['sha256']}))
