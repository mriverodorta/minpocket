#!/usr/bin/env python3
"""Build synthetic, licensed resource fixtures with the production compiler."""
import copy
import importlib.util
import json
import shutil
import struct
import sys
import zlib
from pathlib import Path
from PIL import Image

root=Path(__file__).resolve().parents[3]
spec=importlib.util.spec_from_file_location('theme_tool',root/'production/theme-tool.py')
tool=importlib.util.module_from_spec(spec);spec.loader.exec_module(tool)
out=Path(sys.argv[1]);source=out/'source';source.mkdir(parents=True,exist_ok=True)
shutil.copy2(root/'native/fonts/smooth/inter.ttf',source/'face.ttf')
shutil.copy2(root/'native/fonts/smooth/inter-OFL.txt',source/'OFL.txt')
from fontTools.ttLib import TTFont
wide=TTFont(source/'face.ttf')
wide['hmtx'].metrics={name:(round(advance*1.5),lsb) for name,(advance,lsb) in wide['hmtx'].metrics.items()}
for cp in (48,49):
 name=wide.getBestCmap()[cp];advance,lsb=wide['hmtx'].metrics[name];wide['hmtx'].metrics[name]=(round(advance/4),lsb)
for record in wide['name'].names:
 if record.nameID in (1,4,6,16):wide['name'].setName('Fixture Wide',record.nameID,record.platformID,record.platEncID,record.langID)
wide.save(source/'wide.ttf')
(source/'badge.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 48 48"><path fill="white" d="M4 4H44V44H4Z"/></svg>')
Image.new('RGBA',(8,8),(255,80,30,255)).save(source/'badge.png')
m=json.loads((root/'native/themes/0.json').read_text());m['id']=14;m['name']='Resource fixture'
m['resources']={'fonts':[{'name':'Fixture Inter','file':'face.ttf','license':'OFL.txt'},{'name':'Fixture Second','file':'wide.ttf','license':'OFL.txt'}], 'icon_sets':[{'name':'Fixture Font Icons','fallback':'lucide','license':'OFL.txt','mapping':{'home':{'file':'face.ttf','glyph':'0048'},'star':{'file':'badge.svg'},'folder':{'file':'badge.png'}}}], 'icons':{'mask':{'file':'badge.svg','mask':True},'rgba':{'file':'badge.png'}}}
m['screens']={'home':{'focus':'ok','root':{'type':'overlay','id':'root','children':[{'type':'icon','id':'badge','bind':'asset:mask','width':48,'height':48,'color':'#ff0000'},{'type':'image','id':'rgba','bind':'asset:rgba','x':60,'position':'absolute','width':48,'height':48},{'type':'button','id':'ok','text':'Test','x':120,'position':'absolute','width':100,'height':48}]}}}
def compile(model):
 path=source/'theme.json';path.write_text(json.dumps(model));return tool.compile(path,out/'compiled')
valid=compile(m)
bad=[]
for name,change in [
 ('traversal',lambda x:x['resources']['fonts'][0].update(file='../face.ttf')),
 ('absolute',lambda x:x['resources']['fonts'][0].update(file='/etc/passwd')),
 ('missing-license',lambda x:x['resources']['fonts'][0].pop('license')),
 ('too-many-fonts',lambda x:x['resources'].update(fonts=x['resources']['fonts']*3)),
 ('missing-glyph',lambda x:x['resources']['icon_sets'][0]['mapping']['home'].update(glyph='10FFFF')),
 ('unknown-semantic',lambda x:x['resources']['icon_sets'][0]['mapping'].update(unknown={'file':'badge.png'})),
 ('unknown-fallback',lambda x:x['resources']['icon_sets'][0].update(fallback='unknown')),
 ('oversized-icon',lambda x:x['resources']['icons']['mask'].update(width=10000)),
 ('bad-type',lambda x:x['resources']['icons']['mask'].update(mask='yes')),
 ('unknown-resource',lambda x:x['resources'].update(scripts=[]))]:
 value=copy.deepcopy(m);change(value)
 try:compile(value)
 except (ValueError,KeyError):bad.append(name)
 else:raise AssertionError('Compiler accepted '+name)
(source/'link.ttf').symlink_to('face.ttf') if not (source/'link.ttf').exists() else None
value=copy.deepcopy(m);value['resources']['fonts'][0]['file']='link.ttf'
try:compile(value)
except ValueError:bad.append('symlink')
else:raise AssertionError('Compiler accepted symlink')
(source/'unsafe.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg"><image href="file:///etc/passwd"/></svg>')
value=copy.deepcopy(m);value['resources']['icons']['mask']['file']='unsafe.svg'
try:compile(value)
except ValueError:bad.append('external-svg')
else:raise AssertionError('Compiler accepted external SVG')
# Valid catalog with invalid font bytes must fail runtime selection atomically.
for identity,corrupt in [(13,False),(15,True)]:
 d=out/'compiled'/str(identity)/'resources';d.mkdir(parents=True,exist_ok=True)
 data=bytearray((valid/'resources/font-0.ttf').read_bytes())
 # Valid sfnt checksum, invalid maxp internal range. This formerly reached stb.
 for at in range(12,12+16*struct.unpack_from('>H',data,4)[0],16):
  if data[at:at+4]==b'maxp':struct.pack_into('>II',data,at+8,len(data),0)
  if data[at:at+4]==b'head':head=struct.unpack_from('>I',data,at+8)[0]
 struct.pack_into('>I',data,head+8,0)
 padded=data+bytes(-len(data)%4)
 checksum=sum(struct.unpack('>'+str(len(padded)//4)+'I',padded))&0xffffffff
 struct.pack_into('>I',data,head+8,(0xb1b0afba-checksum)&0xffffffff)
 (d/'font-0.ttf').write_bytes(data)
 body=struct.pack('<4I64s',1,0,len(data),zlib.crc32(data),b'Invalid font')
 manifest=struct.pack('<8s4I',b'MPRSRC1\0',identity,1,len(body),zlib.crc32(body))+body
 if corrupt:manifest=manifest[:-1]+bytes([manifest[-1]^1])
 (d/'catalog.mpr').write_bytes(manifest)
print('Resource compiler:',len(bad),'negative cases passed;',valid)
