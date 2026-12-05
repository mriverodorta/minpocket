#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Cross-field authoring contracts, independent of the native layout implementation."""
import copy,importlib.util,json,sys,tempfile
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2];sys.path.insert(0,str(ROOT/'scripts'))
import screen_document as sd
c=sd.catalog();source=sd.read_json(ROOT/'native/tests/fixtures/screen.json');passed=0

def rejected(label,mutate):
    global passed
    d=copy.deepcopy(source);mutate(d)
    try:sd.normalize(d,c)
    except sd.ScreenError:passed+=1;return
    raise AssertionError('Accepted invalid screen: '+label)

def title(d):return d['root']['children'][0]['children'][1]['children'][0]
def button(d):return d['root']['children'][0]['children'][1]['children'][1]
for path in (ROOT/'framework/screens/examples').glob('*.json'):
    d=sd.normalize(sd.read_json(path),c);assert sd.normalize(d,c)==d;passed+=1
normalized=sd.normalize(source,c);assert sd.normalize(normalized,c)==normalized
assert sd.native_c(normalized,c,'screen_fixture')==sd.native_c(sd.normalize(json.loads(json.dumps(source,sort_keys=True)),c),c,'screen_fixture')
passed+=2
rejected('oversized frame',lambda d:d.update(viewport={'width':4096,'height':4096}))
rejected('root bounds exclude viewport',lambda d:d['root']['layout'].update(max_width=10))
rejected('root must fill viewport',lambda d:d['root']['layout'].update(width=10))
rejected('unsupported document version',lambda d:d.update(version=2))
rejected('boolean version',lambda d:d.update(version=True))
rejected('unknown field',lambda d:d.update(javascript='alert(1)'))
rejected('different registry',lambda d:d.update(registry='other'))
rejected('stale registry hash',lambda d:d.update(registry_hash='0'*64))
rejected('different registry version',lambda d:d.update(registry_version=2))
rejected('unknown component',lambda d:title(d).update(component='browser-widget'))
rejected('unknown component version',lambda d:title(d).update(version=2))
rejected('duplicate ID',lambda d:title(d).update(id='screen'))
rejected('unknown property',lambda d:title(d)['props'].update(css='position:fixed'))
rejected('wrong property type',lambda d:title(d)['props'].update(font_size='19'))
rejected('boolean dimension',lambda d:title(d)['layout'].update(width=True))
rejected('percentage overflow',lambda d:title(d)['layout'].update(width={'percent':101}))
rejected('font size overflow',lambda d:title(d)['props'].update(font_size=113))
rejected('line count overflow',lambda d:title(d)['props'].update(max_lines=17))
rejected('negative margin',lambda d:title(d)['layout'].update(margin={'top':-1}))
rejected('inconsistent bounds',lambda d:title(d)['layout'].update(min_width=200,max_width=100))
rejected('border padding overflow',lambda d:title(d).update(layout={'padding':{'left':128}},style={'border':{'left':1}}))
rejected('bad Moonstone',lambda d:title(d).update(style={'frame':{'art':'moonstone'}}))
rejected('missing token',lambda d:title(d)['props'].update(color='$missing'))
rejected('missing asset',lambda d:d['root']['children'][0]['children'][1]['children'][-1]['props'].update(asset='missing'))
rejected('traversal asset path',lambda d:d['assets']['tile'].update(path='../outside.png'))
rejected('absolute asset path',lambda d:d['assets']['tile'].update(path='/etc/passwd'))
rejected('backslash asset path',lambda d:d['assets']['tile'].update(path='assets\\outside.png'))
rejected('empty asset segment',lambda d:d['assets']['tile'].update(path='assets//tile.png'))
rejected('unknown navigation target',lambda d:button(d)['navigation'].update(down='missing'))
rejected('nonfocusable navigation target',lambda d:button(d)['navigation'].update(down='title'))
rejected('initial focus',lambda d:d.update(initial_focus='missing'))
rejected('unavailable binding',lambda d:title(d)['bindings'].update(value='progress.value'))
rejected('executable binding',lambda d:title(d)['bindings'].update(text='process.run()'))
rejected('fixed hardware binding',lambda d:button(d).update(keybindings={'A':'quit'}))
rejected('leaf with children',lambda d:title(d).update(children=[{'id':'extra','component':'spacer','version':1}]))
rejected('embedded NUL',lambda d:title(d)['props'].update(text='title\0suffix'))
rejected('UTF-8 byte overflow',lambda d:title(d)['props'].update(text='é'*2048))
rejected('invalid Unicode',lambda d:title(d)['props'].update(text='\ud800'))
rejected('layer range',lambda d:title(d).update(layer=11))
rejected('child count',lambda d:d['root'].update(children=[{'id':'n'+str(i),'component':'spacer','version':1} for i in range(33)]))
def deep(d):
    child=d['root']
    for i in range(17):child['children']=[{'id':'depth'+str(i),'component':'container','version':1}];child=child['children'][0]
rejected('depth bound',deep)
def too_many(d):
    d['root']['children']=[{'id':'group'+str(i),'component':'container','version':1,'children':[{'id':f'n{i}_{j}','component':'spacer','version':1} for j in range(32)]} for i in range(4)]
rejected('node bound',too_many)
d=copy.deepcopy(source);title(d)['props']['text']='$100 is literal text';sd.normalize(d,c);passed+=1
d=copy.deepcopy(source);title(d)['props']['font_size']=14.0;assert sd.normalize(d,c)==normalized;passed+=1
# Independent project catalogs can revise metadata and add versioned extensions.
extended=copy.deepcopy(c);extended['name']='org.example.ui';extended['version']=2
extension={'id':1024,'name':'custom','version':2,'children':False,'focusable':False,'properties':{'type':'object','additionalProperties':False,'properties':{'value':{'type':'integer','minimum':0,'maximum':100,'default':0}},'default':{}},'bindings':['visible','enabled','value']}
extended['components'].append(extension);d=copy.deepcopy(source);d['registry']='org.example.ui';d['registry_version']=2;title(d).update(component='custom',version=2,props={'value':5},bindings={'value':'custom.value'})
assert sd.normalize(d,extended)['registry_hash']==sd.digest(extended);assert 'registry_version:2' in sd.typescript(extended);passed+=1
with tempfile.TemporaryDirectory() as directory:
    path=Path(directory)/'duplicate.json';path.write_text('{"version":1,"version":2}')
    try:sd.read_json(path)
    except sd.ScreenError:passed+=1
    else:raise AssertionError('Duplicate JSON key accepted')
print(f'Screen documents: {passed} template, deterministic-output, schema and invalid-input checks passed.')
