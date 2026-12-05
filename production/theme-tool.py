#!/usr/bin/env python3
"""Compile a data-only theme directory for copying to Data/System/Themes/<id>."""
import argparse,importlib.util,json,os,re,struct,zlib
from pathlib import Path
def module(name):
 s=importlib.util.spec_from_file_location(name,Path(__file__).with_name(name+'.py'));m=importlib.util.module_from_spec(s);s.loader.exec_module(m);return m
metadata=module('compile-theme-package');layout=module('compile-theme-layout');resources=module('theme-resources')
def atomic(path,data):
 path.parent.mkdir(parents=True,exist_ok=True);temp=path.with_suffix(path.suffix+'.tmp');temp.write_bytes(data);temp.chmod(0o644);os.replace(temp,path)
def compile(source,destination):
 if source.is_symlink():raise ValueError('Theme source cannot be a symlink')
 m=json.loads(source.read_text());profile=metadata.compile_theme(m);graph=layout.Compiler(m['id']).compile(m)
 assets=m.get('assets',{})
 if not isinstance(assets,dict) or len(assets)>128:raise ValueError('Themes support at most 128 named images')
 resource_files,payloads=resources.compile_resources(m,source.parent);total=sum(len(v)-24 for v in payloads.values())
 if total>4*1024*1024:raise ValueError('Theme icons exceed 4 MiB')
 for name,relative in assets.items():
  if not re.fullmatch('[A-Za-z][A-Za-z0-9_-]{0,62}',name) or not isinstance(relative,str):raise ValueError('Invalid asset name')
  path=Path(relative)
  if path.is_absolute() or '..' in path.parts or not path.parts:raise ValueError('Assets must be relative theme files')
  current=source.parent
  for part in path.parts:
   current=current/part
   if current.is_symlink():raise ValueError('Assets cannot use symlinks')
  from PIL import Image
  with Image.open(current) as image:
   w,h=image.size
   if not 1<=w<=1920 or not 1<=h<=1440:raise ValueError('Asset dimensions exceed 1920x1440')
   pixels=image.convert('RGBA').tobytes()
   # Runtime stores little-endian 0xRRGGBBAA words.
   body=b''.join(pixels[i:i+4][::-1] for i in range(0,len(pixels),4));total+=len(body)
   if len(body)>4*1024*1024:raise ValueError('Each theme image must fit the 4 MiB resident cache')
   if total>64*1024*1024:raise ValueError('Installed theme images exceed 64 MiB')
   payloads[name]=struct.pack('<8s4I',b'MPASSET1',w,h,len(body),zlib.crc32(body))+body
 target=destination/str(m['id']);target.mkdir(parents=True,exist_ok=True)
 if target.is_symlink():raise ValueError('Destination cannot be a symlink')
 for name,data in resource_files.items():atomic(target/name,data)
 for name,data in payloads.items():atomic(target/'assets'/f'{name}.mpa',data)
 atomic(target/'theme.json',(json.dumps(m,indent=2)+'\n').encode());atomic(target/'theme.mpt',profile);atomic(target/'layout.mpl',graph)
 if 'resources/catalog.mpr' not in resource_files:(target/'resources/catalog.mpr').unlink(missing_ok=True)
 return target
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('source',type=Path);p.add_argument('destination',type=Path);a=p.parse_args()
 try:print(compile(a.source,a.destination))
 except (ValueError,KeyError,OSError) as e:p.exit(2,str(e)+'\n')
