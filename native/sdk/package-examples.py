#!/usr/bin/env python3
"""Create ordinary ZIP .app examples; no proprietary packaging format is required."""
from pathlib import Path
import argparse,json,stat,struct,zipfile,zlib
parser=argparse.ArgumentParser();parser.add_argument('--c',type=Path,required=True);parser.add_argument('--rust',type=Path,required=True);parser.add_argument('--output',type=Path,required=True);parser.add_argument('--version',default='1.0.0');args=parser.parse_args();args.output.mkdir(parents=True,exist_ok=True)
sdk=Path(__file__).resolve().parent
for language,entry,source,extra,interpreter in [('c','app',args.c,{},None),('python','app.py',sdk/'examples/hello.py',{'python3.12':1},'python3.12:python3'),('lua','app.lua',sdk/'examples/hello.lua',{'minpocket-lua':1},'lua5.4:lua'),('rust','app',args.rust,{'compiler':1},None)]:
    manifest={'format':1,'id':'org.minpocket.example.'+language,'name':'SDK / '+language.title(),'version':args.version,'target':'minpocket-aarch64-musl-v1','kind':'ui','entry':{'path':entry},'requires':dict({'base':1,'minpocket-sdk':1},**extra),'background':True,'integration':{'display':'minpocket-v1','audio':'minpocket-v1','tray':True,'events':True},'icon':'icon.mps'}
    if interpreter:manifest['entry']['interpreter']=interpreter
    # Synthetic indexed icon. Keep the archive independent of publisher artwork.
    w,h=240,144;palette=[0x24283b,0x414868,0x7dcfff,0x7aa2f7,0x9d7cd8]+[0]*251
    indices=bytes(2 if 35<x<205 and 35<y<60 else 3 if 35<x<145 and 80<y<95 else 1 if 20<x<220 and 20<y<124 else 0 for y in range(h) for x in range(w))
    body=struct.pack('<256I',*palette)+indices;icon=struct.pack('<8sIIII',b'MPART1\0\0',w,h,len(body),zlib.crc32(body))+body
    with zipfile.ZipFile(args.output/(language+'.app'),'w',zipfile.ZIP_DEFLATED) as archive:
        for name,data,mode in [('manifest.json',json.dumps(manifest,indent=2).encode(),0o644),(entry,source.read_bytes(),0o755),('icon.mps',icon,0o644)]:
            info=zipfile.ZipInfo(name,(2026,1,1,0,0,0));info.create_system=3;info.external_attr=(stat.S_IFREG|mode)<<16;info.compress_type=zipfile.ZIP_DEFLATED;archive.writestr(info,data)
    print(language)
