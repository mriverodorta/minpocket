"""Build the optional store runtime ZIPs (compiler runtime, libffi, Python, Lua); never execute target interpreters."""
from pathlib import Path
import hashlib,json,os,re,stat,subprocess,sys,zipfile
root,out,build=map(Path,sys.argv[1:4]);out.mkdir(parents=True,exist_ok=True)
sdk=Path(__file__).resolve().parent.parent/'native/sdk'
records={}
def pack(identity,release,requires,commands,files):
    manifest={'format':1,'id':identity,'abi':1,'release':release,'requires':dict(base=1,**requires),'commands':commands,'libraries':sorted(n for n in files if n.startswith('lib/') and '.so' in n)}
    archive=out/(identity+'.runtime')
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        items=dict(files);items['runtime.json']=(json.dumps(manifest,sort_keys=True,indent=2)+'\n').encode()
        for name,value in sorted(items.items()):
            info=zipfile.ZipInfo(name,(2026,1,1,0,0,0));info.create_system=3;info.compress_type=zipfile.ZIP_DEFLATED
            if isinstance(value,Path):
                if value.is_symlink():
                    # All exposed aliases refer to siblings within their runtime.
                    target=value.resolve().name;data=target.encode();mode=stat.S_IFLNK|0o777
                    if str(Path(name).parent/target) not in items:raise SystemExit('Unpacked symlink target: '+name)
                else:data=value.read_bytes();mode=stat.S_IFREG|(0o755 if value.stat().st_mode&0o111 else 0o644)
            else:data=value;mode=stat.S_IFREG|0o644
            info.external_attr=mode<<16;z.writestr(info,data)
    os.chmod(archive,0o600);records[identity]={'release':release,'archive_bytes':archive.stat().st_size,'sha256':hashlib.sha256(archive.read_bytes()).hexdigest(),'requires':manifest['requires']}
def libraries(pattern):
    files={}
    for directory in ['lib','usr/lib']:
        for file in (root/directory).glob(pattern):
            if file.is_file():files['lib/'+file.name]=file
    return files
# The SDK, UI, style, themes, shell and zlib are OS runtimes inside the /usr system image
# (production/pack-system-image.py). Only optional runtimes that apps install from the store are packed here.
compiler=libraries('libgcc_s.so*')
# Locate the pinned GCC source rather than assuming its release.
compiler['licenses/GCC-Runtime-Exception.txt']=next(build.glob('host-gcc-final-*/COPYING.RUNTIME'))
compiler['licenses/GPL-3.0.txt']=next(build.glob('host-gcc-final-*/COPYING3'))
pack('compiler','gcc-runtime-r1',{}, {},compiler)
ffi=libraries('libffi.so*');ffi['licenses/libffi.txt']=build/'libffi-3.4.6/LICENSE'
pack('ffi','3.4.6-r1',{}, {},ffi)
python=libraries('libpython3.12.so*')
for path in (root/'usr/lib/python3.12').rglob('*'):
    if path.is_file():python['lib/python3.12/'+str(path.relative_to(root/'usr/lib/python3.12'))]=path
python['bin/python3']=root/'usr/bin/python3.12';python['licenses/Python.txt']=build/'python3-3.12.15/LICENSE'
pack('python3.12','3.12.15-r1',{'ffi':1,'zlib':1},{'python3':'bin/python3'},python)
lua=libraries('liblua.so*');lua['bin/lua']=root/'usr/bin/lua';lua['bin/luac']=root/'usr/bin/luac';lua['licenses/Lua.html']=build/'lua-5.4.8/doc/readme.html'
pack('lua5.4','5.4.8-r1',{}, {'lua':'bin/lua','luac':'bin/luac'},lua)
pack('minpocket-lua','1.1.3-r1',{'minpocket-sdk':1,'lua5.4':1},{},{'lib/lua/5.4/minpocket.so':root/'opt/minpocket-sdk/lua/minpocket.so','licenses/MinPocket-GPL-2.0.txt':sdk/'COPYING'})
# ELF dependency audit catches accidental unqualified dependencies in runtime packs.
provided={p.name for directory in ['lib','usr/lib'] for p in (root/directory).glob('libc.so*')}
provided|={Path(n).name for group in [ffi,python,lua,compiler] for n in group if n.startswith('lib/')}
# Provided by the OS system image (/usr/lib).
provided|={'libc.so','libc.so.6','libminpocket.so.1','libz.so.1','liblua.so','liblua.so.5.4','libffi.so.8','libpython3.12.so.1.0'}
for group in [ffi,python,lua,compiler]:
    for path in group.values():
        if not isinstance(path,Path) or path.read_bytes()[:4]!=b'\x7fELF':continue
        headers=subprocess.check_output(['readelf','-d',path],text=True)
        for name in re.findall(r'\(NEEDED\).*?\[([^\]]+)\]',headers):
            if name not in provided:raise SystemExit(f'Unqualified runtime dependency {path}: {name}')
(out/'runtimes.json').write_text(json.dumps(records,indent=2)+'\n')
print(json.dumps(records))
