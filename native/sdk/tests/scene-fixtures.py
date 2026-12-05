#!/usr/bin/env python3
"""Synthetic fixtures exercise compiler limits and independent C validation."""
import importlib.util,json,struct,sys,zlib
from pathlib import Path
root=Path(__file__).resolve().parents[3]
spec=importlib.util.spec_from_file_location('compiler',root/'production/compile-theme-layout.py');mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
def button(i,**kw):return dict(type='button',id=i,text=i,width=140,height=48,background='panel',focus_background='focus_bg',on={'accept':'test.activate'},**kw)
a=button('alpha',navigation={'right':'games','down':{'target':'beta','when':'always'}})
b=button('beta',bind='disabled',navigation={'up':'alpha'})
grid=dict(type='collection',id='games',bind='games',width=400,height=200,columns=2,rows=2,gap=4,wrap=True,navigation={'left':'alpha'},on={'accept':'item.action'},children=[dict(type='column',id='card',children=[dict(type='text',id='caption',bind='item.title',width='grow',height='grow',focus_background='focus_bg')])])
m=dict(format=1,id=0,screens={'home':dict(focus='alpha',root=dict(type='column',id='root',padding=10,gap=12,children=[dict(type='row',id='top',height=200,children=[a,grid]),b,button('details',on_override=None)]))})
m['screens']['home']['root']['children'][-1].pop('on_override');m['screens']['home']['root']['children'][-1]['on']={'accept':'screen:details'}
m['screens']['details']=dict(focus='close',root=dict(type='column',id='detailroot',children=[dict(type='text',id='heading',text='Details',width='grow',height=50),button('close')]))
m['screens']['details']['root']['children'][1]['on']={'accept':'back','back':'back'}
def compile(m):return mod.Compiler(m['id']).compile(m)
m['screens']['home']['root']['children'].append(dict(type='image',id='badge',bind='asset-of:badge.name',position='absolute',x=900,y=600,width=16,height=16))
(out/'assets').mkdir(exist_ok=True);body=struct.pack('<4I',*([0x12ab34ff]*4));(out/'assets/badge.mpa').write_bytes(struct.pack('<8s4I',b'MPASSET1',2,2,len(body),zlib.crc32(body))+body)
valid=compile(m);(out/'valid.mpl').write_bytes(valid);(out/'valid.json').write_text(json.dumps(m,indent=2))
other=json.loads(json.dumps(m));other['screens']['home']['root']['type']='row';other['screens']['home']['root']['children'][0]['width']=560;other['screens']['home']['root']['children'][0]['height']='grow';other['screens']['home']['root']['children'][0]['children'][0]['navigation']['right']={'target':'details','when':'always'}
(out/'different.mpl').write_bytes(compile(other))
for name,change in [('badcrc',lambda b:b.__setitem__(-2,b[-2]^1)),('badparent',lambda b:struct.pack_into('<I',b,32+48+192+8,255)),('badref',lambda b:struct.pack_into('<I',b,32+48+2*192+29*4,255))]:
 b=bytearray(valid);change(b)
 if name!='badcrc':struct.pack_into('<I',b,28,zlib.crc32(b[32:]))
 (out/(name+'.mpl')).write_bytes(b)
(out/'truncated.mpl').write_bytes(valid[:-1]);(out/'writable.mpl').write_bytes(valid);(out/'writable.mpl').chmod(0o666)
try:(out/'symlink.mpl').unlink()
except FileNotFoundError:pass
(out/'symlink.mpl').symlink_to('valid.mpl')
# Compiler rejects ambiguous focus and unbounded trees before shipping.
for mutate in [lambda x:x['screens']['home'].update(focus='missing'),lambda x:x['screens']['home']['root']['children'][0]['children'][0].update(navigation={'right':'missing'}),lambda x:x['screens']['home']['root'].update(width='101%'),lambda x:x['screens']['home']['root'].update(extra=1)]:
 x=json.loads(json.dumps(m));mutate(x)
 try:compile(x)
 except ValueError:continue
 raise AssertionError('Compiler accepted invalid document')
# reserve_lines: fit-height start-anchored text only; sets the reserved-lines flag (262144).
def reserved(**kw):
 x=json.loads(json.dumps(m));x['screens']['home']['root']['children'].append(dict(type='text',id='blurb',bind='blurb',width='grow',lines=4,**kw));return compile(x)
assert reserved(height='fit',reserve_lines=True)!=reserved(height='fit')
for kw in [dict(height=80,reserve_lines=True),dict(height='fit',anchor='last-line',reserve_lines=True),dict(height='fit',reserve_lines=1)]:
 try:reserved(**kw)
 except ValueError:continue
 raise AssertionError('Compiler accepted invalid reserved lines')
# fit_rows (T097): collections only, one fixed-height item template, boolean.
def fitted(**kw):
 x=json.loads(json.dumps(m));g=x['screens']['home']['root']['children'][0]['children'][1];g['children'][0]['height']=kw.pop('item',40);g.update(**kw);return compile(x)
assert fitted(fit_rows=True)!=fitted()
for kw in [dict(fit_rows=1),dict(fit_rows=True,item='grow')]:
 try:fitted(**kw)
 except ValueError:continue
 raise AssertionError('Compiler accepted invalid fit_rows')
try:
 x=json.loads(json.dumps(m));x['screens']['home']['root']['children'].append(dict(type='column',id='notcollection',fit_rows=True,children=[dict(type='spacer',id='sp',height=4)]));compile(x)
 raise AssertionError('Compiler accepted fit_rows outside a collection')
except ValueError:pass
print('Scene compiler fixtures passed')

center=dict(format=1,id=0,screens={'home':dict(focus='center',background='#000000',root=dict(type='column',id='centerRoot',children=[dict(type='button',id='center',text='H',width=200,height=60,font=24,align_y='center',color='#ffffff',focus_color='#ffffff',background='#000000',focus_background='#000000')]))})
(out/'centered.mpl').write_bytes(compile(center))
