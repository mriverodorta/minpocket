# SPDX-License-Identifier: GPL-2.0-only
"""Screen format 1: shared metadata, bounded validation and native table emission."""
from pathlib import Path, PurePosixPath
import copy
import hashlib
import json
import math
import re

ROOT = Path(__file__).resolve().parent.parent
CATALOG = ROOT / 'framework/screens/components.json'
IDENTIFIER = r'^[A-Za-z][A-Za-z0-9_.-]{0,62}$'
DIRECTIONS = ['up', 'down', 'left', 'right', 'next', 'previous']

class ScreenError(ValueError):
    pass

def fail(path, message):
    raise ScreenError(f'{path}: {message}')

def pairs(items):
    result = {}
    for key, value in items:
        if key in result:
            fail('$', f'duplicate JSON key {key!r}')
        result[key] = value
    return result

def read_json(path):
    raw = Path(path).read_bytes()
    if len(raw) > 1024 * 1024:
        fail('$', 'document exceeds 1 MiB')
    try:
        return json.loads(raw, object_pairs_hook=pairs, parse_constant=lambda x: fail('$', f'invalid number {x}'))
    except (UnicodeError, json.JSONDecodeError) as error:
        raise ScreenError(f'Invalid JSON: {error}') from error

def canonical(value):
    return json.dumps(value, sort_keys=True, separators=(',', ':'), ensure_ascii=False)

def digest(value):
    return hashlib.sha256(canonical(value).encode()).hexdigest()

def validate(value, schema, path='$', defaults=False):
    if type(value)is float and (schema.get('type')=='integer' or type(schema.get('const'))is int) and math.isfinite(value) and value.is_integer():
        value=int(value)
    if 'oneOf' in schema:
        matches = []
        for branch in schema['oneOf']:
            try:
                matches.append(validate(value, branch, path, defaults))
            except ScreenError:
                pass
        if len(matches) != 1:
            fail(path, 'expected exactly one permitted value format')
        return matches[0]
    if 'const' in schema and (type(value) is not type(schema['const']) or value != schema['const']):
        fail(path, f'expected {schema["const"]!r}')
    kind = schema.get('type')
    types = {'object': dict, 'array': list, 'string': str, 'integer': int, 'boolean': bool}
    if kind and type(value) is not types[kind]:
        fail(path, f'expected {kind}')
    if 'enum' in schema and value not in schema['enum']:
        fail(path, 'unsupported value')
    if kind == 'object':
        props = schema.get('properties', {})
        for key in schema.get('required', []):
            if key not in value:
                fail(path, f'missing {key}')
        if len(value) > schema.get('maxProperties', 1024):
            fail(path, 'too many properties')
        result = {}
        for key, item in value.items():
            if 'propertyNames' in schema:
                validate(key, schema['propertyNames'], path + '.' + key)
            rule = props.get(key, schema.get('additionalProperties', {}))
            if rule is False:
                fail(path, f'unknown property {key}')
            result[key] = validate(item, rule if isinstance(rule, dict) else {}, path + '.' + key, defaults)
        if defaults:
            for key, rule in props.items():
                if key not in result and 'default' in rule:
                    result[key] = validate(copy.deepcopy(rule['default']), rule, path + '.' + key, True)
        return result
    if kind == 'array':
        if not schema.get('minItems', 0) <= len(value) <= schema.get('maxItems', 1024):
            fail(path, 'invalid item count')
        return [validate(v, schema.get('items', {}), f'{path}[{i}]', defaults) for i, v in enumerate(value)]
    if kind == 'integer':
        if not schema.get('minimum', -2**31) <= value <= schema.get('maximum', 2**31 - 1):
            fail(path, 'outside permitted range')
    if kind == 'string':
        if '\x00' in value or not schema.get('minLength', 0) <= len(value) <= schema.get('maxLength', 1023):
            fail(path, 'invalid string length or embedded NUL')
        try:
            if len(value.encode('utf-8')) > 4096:
                fail(path, 'string exceeds UTF-8 byte limit')
        except UnicodeError:
            fail(path, 'invalid Unicode scalar value')
        if 'pattern' in schema and re.fullmatch(schema['pattern'], value) is None:
            fail(path, 'invalid string format')
    return value

def catalog(path=CATALOG):
    c = read_json(path)
    if set(c) != {'format','version','name','limits','layout','style','components'} or c['format'] != 'minpocket.components' or type(c['version']) is not int or not 1 <= c['version'] <= 65535:
        fail('catalog', 'unsupported registry format/version')
    validate(c['name'], {'type':'string','pattern':IDENTIFIER}, 'catalog.name')
    if c['limits'] != {'nodes':128,'depth':16,'children':32,'properties':16,'assets':64,'text_bytes':4095}:
        fail('catalog', 'unsupported native bounds')
    names, ids = set(), set()
    if not 1 <= len(c['components']) <= 32:
        fail('catalog', 'invalid component count')
    for comp in c['components']:
        if set(comp) != {'id','name','version','children','focusable','properties','bindings'}:
            fail('catalog', 'invalid component definition')
        validate(comp['name'], {'type':'string','pattern':IDENTIFIER}, 'catalog.name')
        if type(comp['id']) is not int or not 1 <= comp['id'] <= 65534 or comp['id'] in ids or comp['name'] in names:
            fail('catalog', 'duplicate or invalid component identity')
        ids.add(comp['id']); names.add(comp['name'])
        if type(comp['children']) is not bool or type(comp['focusable']) is not bool:
            fail('catalog', 'component flags must be boolean')
        if type(comp['version']) is not int or not 1 <= comp['version'] <= 65535:
            fail('catalog', 'unsupported component version')
        props = comp['properties']['properties']
        if len(props) > 16 or any(rule.get('type') not in ['string','integer','boolean'] or 'default' not in rule for rule in props.values()):
            fail('catalog', 'unsupported native property definition')
        for key, rule in props.items():
            validate(key, {'type':'string','pattern':IDENTIFIER}, 'catalog.property')
            validate(rule['default'], rule, 'catalog.default')
            if 'enum' in rule and (any(type(v)is not str or '|' in v or len(v.encode())>63 for v in rule['enum']) or len('|'.join(rule['enum']))>253):
                fail('catalog', 'unsupported native enum choices')
        if any(key not in ['visible','enabled'] and (key not in props or value_kind(props[key])=='MP_SCREEN_COLOR') for key in comp['bindings']):
            fail('catalog', 'unsupported binding target')
    return c

def object_schema(props, required=(), **extra):
    return dict({'type':'object','additionalProperties':False,'properties':props,'required':list(required)}, **extra)

def screen_schema(c):
    name = {'type':'string','pattern':IDENTIFIER}
    node_props = {
        'id':name,'component':{'type':'string','enum':[x['name'] for x in c['components']]},
        'version':{'type':'integer','minimum':1,'maximum':65535},'layer':{'type':'integer','minimum':1,'maximum':10,'default':1},
        'visible':{'type':'boolean','default':True},'enabled':{'type':'boolean','default':True},
        'focusable':{'type':'boolean'},'layout':c['layout'],'style':c['style'],
        'props':{'type':'object'},'bindings':object_schema({k:name for k in dict.fromkeys(key for component in c['components'] for key in component['bindings'])}),
        'navigation':object_schema({k:name for k in DIRECTIONS}),
        'actions':object_schema({'activate':name,'back':name}),
        'children':{'type':'array','maxItems':32,'items':{'$ref':'#/$defs/node'}}}
    conditions = []
    for comp in c['components']:
        then = {'properties':{'version':{'const':comp['version']},'props':comp['properties'],'bindings':object_schema({key:name for key in comp['bindings']})}}
        if not comp['children']:
            then['properties']['children'] = {'type':'array','maxItems':0}
        conditions.append({'if':{'properties':{'component':{'const':comp['name']}}},'then':then})
    node = object_schema(node_props,['id','component','version'],allOf=conditions)
    asset = object_schema({'path':{'type':'string','minLength':1,'maxLength':255},'width':{'type':'integer','minimum':1,'maximum':4096},'height':{'type':'integer','minimum':1,'maximum':4096}},['path','width','height'])
    return {'$schema':'https://json-schema.org/draft/2020-12/schema','$id':'https://minpocket.local/schema/screen-v1.json','title':'MinPocket screen document 1',**object_schema({
        'format':{'const':'minpocket.screen'},'version':{'const':1},'id':name,
        'registry':{'const':c['name']},'registry_version':{'const':c['version']},'registry_hash':{'const':digest(c),'default':digest(c)},
        'viewport':object_schema({'width':{'type':'integer','minimum':1,'maximum':4096},'height':{'type':'integer','minimum':1,'maximum':4096}},['width','height']),
        'tokens':{'type':'object','maxProperties':64,'propertyNames':name,'additionalProperties':{'type':'string','pattern':'^#[0-9a-fA-F]{6}$'},'default':{}},
        'assets':{'type':'object','maxProperties':64,'propertyNames':name,'additionalProperties':asset,'default':{}},
        'initial_focus':name,'root':{'$ref':'#/$defs/node'}},['format','version','id','registry','registry_version','viewport','root']),
        '$defs':{'node':node}}

def normalize(document, c):
    if isinstance(document, dict) and document.get('registry_hash') == '36defd3eccc5c16456ed6c0a887ed2db6d6f0a4c4e0b361bc006db0945ef8d55':
        previous = {**c, 'components': [x for x in c['components'] if x['name'] != 'scroll-container']}
        if digest(previous) == document['registry_hash']:
            document = {**document, 'registry_hash': digest(c)}
    schema = screen_schema(c)
    root_rule = copy.deepcopy(schema); root_rule['properties']['root'] = {'type':'object'}
    d = validate(document, root_rule, defaults=True)
    if d['viewport']['width'] * d['viewport']['height'] > 1024*1024:
        fail('viewport','frame exceeds 1,048,576 pixels')
    nodes, ids = [], set(); mapping = {x['name']:x for x in c['components']}
    def node(value, depth, parent_layer):
        if depth > 16 or len(nodes) >= 128:
            fail('root', 'tree exceeds native node/depth limits')
        path = 'node.' + str(value.get('id','?')) if isinstance(value,dict) else 'node'
        rule = copy.deepcopy(schema['$defs']['node']); rule.pop('allOf'); rule['properties']['children']['items'] = {'type':'object'}
        n = validate(value, rule, path, True)
        n['layer'] = value.get('layer', parent_layer)
        if n['id'] in ids:
            fail(path, 'duplicate node ID')
        ids.add(n['id']); nodes.append(n)
        comp = mapping[n['component']]
        if n['version'] != comp['version']:
            fail(path+'.version', 'component version does not match the registry')
        n['focusable'] = n.get('focusable', comp['focusable'])
        n['props'] = validate(n.get('props',{}),comp['properties'],path+'.props',True)
        n['bindings'] = validate(n.get('bindings',{}),object_schema({k:{'type':'string','pattern':IDENTIFIER} for k in comp['bindings']}),path+'.bindings')
        n.setdefault('navigation',{}); n.setdefault('actions',{})
        if n['actions'] and not n['focusable']:
            fail(path, 'actions require a focusable node')
        lay, style = n['layout'], n['style']
        for axis in ['width','height']:
            low, high = lay['min_'+axis],lay['max_'+axis]
            if low > high or (type(lay[axis]) is int and not low <= lay[axis] <= high):
                fail(path+'.layout', 'inconsistent size bounds')
        if any(lay['padding'][k]+style['border'][k] > 128 for k in ['top','right','bottom','left']):
            fail(path, 'combined padding and border exceeds 128px')
        if style['frame']['art'] == 'moonstone' and (style['border']['top'] or style['border']['right'] or style['border']['left'] != style['border']['bottom'] or not 6 <= style['border']['left'] <= 32 or style['border_style'] != 'solid' or any(style['radius'].values())):
            fail(path+'.style.frame','invalid Moonstone border geometry')
        def colors(obj):
            for key,v in obj.items():
                if isinstance(v,dict):colors(v)
                elif isinstance(v,str) and v.startswith('$') and v[1:] not in d['tokens']:
                    fail(path, 'unresolved color token '+v)
        colors(style)
        for key,v in n['props'].items():
            rule=comp['properties']['properties'][key]
            if value_kind(rule)=='MP_SCREEN_COLOR' and v.startswith('$') and v[1:] not in d['tokens']:
                fail(path, 'unresolved color token '+v)
        for key,v in n['props'].items():
            if isinstance(v,str) and len(v.encode()) > comp['properties']['properties'][key].get('maxLength',1023):
                fail(path+'.props.'+key, 'exceeds UTF-8 byte limit')
        if n['component']=='image' and n['props']['asset'] and n['props']['asset'] not in d['assets']:
            fail(path+'.props.asset', 'unknown asset reference')
        children = n.get('children',[])
        if children and not comp['children']:
            fail(path, 'component does not accept children')
        n['children'] = [node(child,depth+1,n['layer']) for child in children]
        return n
    d['root'] = node(d['root'],1,1)
    if d['root']['component'] != 'container':
        fail('root','root must be a container')
    root_layout=d['root']['layout']
    if any(not root_layout['min_'+axis] <= d['viewport'][axis] <= root_layout['max_'+axis] for axis in ['width','height']):
        fail('root.layout','root bounds must contain the viewport')
    if any(root_layout[k] not in ['auto',{'percent':100}] for k in ['width','height']) or any(root_layout['margin'].values()) or root_layout['offset_x'] or root_layout['offset_y'] or root_layout['anchor_x']!='start' or root_layout['anchor_y']!='start':
        fail('root.layout','root fills the viewport; position nested containers instead')
    for key,a in d['assets'].items():
        path = a['path']; parts = path.split('/')
        if path.startswith('/') or '\\' in path or any(p in ['', '.', '..'] for p in parts) or any(ord(ch)<32 for ch in path) or len(path.encode())>255:
            fail('assets.'+key,'asset path must stay package-relative')
    lookup={n['id']:n for n in nodes}
    for n in nodes:
        for target in n['navigation'].values():
            if target not in lookup or not lookup[target]['focusable']:
                fail('node.'+n['id']+'.navigation','target must reference a focusable node')
    if 'initial_focus' in d and (d['initial_focus'] not in lookup or not lookup[d['initial_focus']]['focusable']):
        fail('initial_focus','unknown or nonfocusable target')
    return json.loads(canonical(d))

def cstr(value):
    body = ''
    for byte in value.encode('utf-8'):
        body += chr(byte) if 32<=byte<127 and byte not in [34,92] else '\\%03o'%byte
    return '"'+body+'"'

def value_kind(rule):
    return 'MP_SCREEN_COLOR' if 'pattern' in rule and rule['pattern'].startswith('^(#') else {'string':'MP_SCREEN_STRING','integer':'MP_SCREEN_INTEGER','boolean':'MP_SCREEN_BOOLEAN'}[rule['type']]

def registry_c(c):
    lines=['// SPDX-License-Identifier: GPL-2.0-only','// Generated by scripts/minpocket-screen.py registry.','#include "screen.h"']
    for i,comp in enumerate(c['components']):
        if not comp['properties']['properties']:continue
        lines.append(f'static const struct mp_screen_property_spec props_{i}[] = {{')
        for name,rule in comp['properties']['properties'].items():
            choices='|'+'|'.join(rule['enum'])+'|' if 'enum' in rule else ''
            max_bytes=rule.get('maxLength',max(map(len,rule.get('enum',['']))))
            lines.append('{'+','.join([cstr(name),value_kind(rule),str(rule.get('minimum',0)),str(rule.get('maximum',0xffffff if value_kind(rule)=='MP_SCREEN_COLOR' else 1)),str(max_bytes),str(int(name in comp['bindings'])),cstr(choices)])+'},')
        lines.append('};')
    lines.append('const struct mp_screen_component mp_screen_core_components[] = {')
    for i,comp in enumerate(c['components']):
        count=len(comp['properties']['properties']);lines.append('{'+','.join([str(comp['id']),str(comp['version']),cstr(comp['name']),cstr(digest(comp)),str(int(comp['children'])),str(int(comp['focusable'])),str(count),f'props_{i}' if count else 'NULL'])+'},')
    lines += ['};',f'const unsigned mp_screen_core_component_count={len(c["components"])};',f'const char mp_screen_core_catalog_hash[]={cstr(digest(c))};',f'const char mp_screen_core_registry_name[]={cstr(c["name"])};',f'const unsigned mp_screen_core_registry_version={c["version"]};']
    return '\n'.join(lines)+'\n'

def native_c(d,c,symbol):
    if not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*',symbol):fail('symbol','invalid C identifier')
    defs={x['name']:x for x in c['components']};nodes=[]
    def flatten(n,parent):
        index=len(nodes);nodes.append((n,parent))
        for child in n['children']:flatten(child,index)
    flatten(d['root'],65535);indices={n['id']:i for i,(n,_) in enumerate(nodes)}
    def color(v):return int((d['tokens'][v[1:]] if v.startswith('$') else v)[1:],16)
    def val(v,rule):
        kind=value_kind(rule)
        return '{'+kind+','+str(color(v) if kind=='MP_SCREEN_COLOR' else int(v) if kind in ['MP_SCREEN_INTEGER','MP_SCREEN_BOOLEAN'] else 0)+','+(cstr(v) if kind=='MP_SCREEN_STRING' else 'NULL')+'}'
    def cs(obj):
        if isinstance(obj,dict):return '{'+','.join('.'+k+'='+cs(v) for k,v in obj.items())+'}'
        if isinstance(obj,str):return hex(color(obj))
        return str(int(obj))
    def length(v):return '{'+('MP_SCREEN_AUTO,0' if v=='auto' else 'MP_SCREEN_PIXELS,'+str(v) if type(v)is int else 'MP_SCREEN_PERCENT,'+str(v['percent']))+'}'
    enums={'border_style':['solid','dashed','dotted'],'blend_mode':['normal','multiply','screen','overlay','darken','lighten','difference','exclusion','add'],'art':['none','moonstone']}
    lines=['// SPDX-License-Identifier: GPL-2.0-only','// Generated native screen tables. Do not edit.','#include "screen/screen.h"']
    for i,(n,_) in enumerate(nodes):
        comp=defs[n['component']]
        if n['props']:
            lines.append(f'static const struct mp_screen_property {symbol}_props_{i}[]={{')
            for key in sorted(n['props']):
                v=n['props'][key];lines.append('{'+cstr(key)+','+val(v,comp['properties']['properties'][key])+'},')
            lines.append('};')
        if n['bindings']:
            lines.append(f'static const struct mp_screen_binding {symbol}_bindings_{i}[]={{'+','.join('{'+cstr(k)+','+cstr(v)+'}' for k,v in sorted(n['bindings'].items()))+'};')
    if d['assets']:
        lines.append(f'static const struct mp_screen_asset {symbol}_assets[]={{')
        for key,a in d['assets'].items():lines.append('{'+','.join([cstr(key),cstr(a['path']),str(a['width']),str(a['height'])])+'},')
        lines.append('};')
    lines.append(f'static const struct mp_screen_node {symbol}_nodes[]={{')
    for i,(n,parent) in enumerate(nodes):
        comp=defs[n['component']];lay=copy.deepcopy(n['layout']);style=copy.deepcopy(n['style'])
        flow=['row','column','overlay'].index(lay.pop('flow'));w=lay.pop('width');h=lay.pop('height');grow=lay.pop('grow');shrink=lay.pop('shrink');clip=lay.pop('clip')
        lay['orientation']=1 if flow==1 else 0;lay['direction']=0;lay['overflow']=1
        for k in ['align','anchor_x','anchor_y']:lay[k]=['start','center','end','stretch'].index(lay[k])
        lay['justify']=['start','center','end','space-between','space-around','space-evenly'].index(lay['justify']);lay['width']=0;lay['height']=0
        if clip:style['clip_children']=True
        style['frame']['art']=enums['art'].index(style['frame']['art'])
        for k in ['border_style','blend_mode']:style[k]=enums[k].index(style[k])
        fields={'id':cstr(n['id']),'component':comp['id'],'component_version':comp['version'],'component_schema':cstr(digest(comp)),'parent':parent,'layer':n['layer'],'visible':int(n['visible']),'enabled':int(n['enabled']),'focusable':int(n['focusable']),'layout':'{.box='+cs(lay)+',.width='+length(w)+',.height='+length(h)+',.flow='+str(flow)+',.grow='+str(grow)+',.shrink='+str(shrink)+'}', 'style':cs(style),'property_count':len(n['props']),'properties':f'{symbol}_props_{i}' if n['props'] else 'NULL','binding_count':len(n['bindings']),'bindings':f'{symbol}_bindings_{i}' if n['bindings'] else 'NULL','navigation':'{'+','.join(str(indices[n['navigation'][k]]) if k in n['navigation'] else 'MP_SCREEN_NONE' for k in DIRECTIONS)+'}','activate':cstr(n['actions'].get('activate','')),'back':cstr(n['actions'].get('back',''))}
        lines.append('{'+','.join('.'+k+'='+str(v) for k,v in fields.items())+'},')
    lines.append('};');initial=indices[d['initial_focus']] if 'initial_focus'in d else next((i for i,(n,_) in enumerate(nodes) if n['focusable']),65535)
    lines.append(f'const struct mp_screen_document {symbol}={{'+','.join(['.version=1','.registry_version='+str(c['version']),'.id='+cstr(d['id']),'.registry='+cstr(c['name']),'.registry_hash='+cstr(digest(c)),'.width='+str(d['viewport']['width']),'.height='+str(d['viewport']['height']),'.node_count='+str(len(nodes)),'.asset_count='+str(len(d['assets'])),f'.nodes={symbol}_nodes','.assets='+(symbol+'_assets' if d['assets'] else 'NULL'),'.initial_focus='+str(initial)])+'};')
    return '\n'.join(lines)+'\n'

def typescript(c):
    def ts(rule):
        if rule.get('pattern','').startswith('^(#'):return 'ColorValue'
        if 'oneOf'in rule:return ' | '.join(ts(x) for x in rule['oneOf'])
        if 'const'in rule:return json.dumps(rule['const'])
        if 'enum'in rule:return ' | '.join(json.dumps(x) for x in rule['enum'])
        if rule.get('type')=='object' and not rule.get('properties'):return 'Record<string, never>'
        if rule.get('type')=='object':return '{ '+ '; '.join(json.dumps(k)+('' if k in rule.get('required',[]) else '?')+': '+ts(v) for k,v in rule.get('properties',{}).items())+' }'
        return {'string':'string','integer':'number','boolean':'boolean'}[rule['type']]
    lines=['// SPDX-License-Identifier: GPL-2.0-only','// Generated from components.json. No browser layout implementation lives here.','export type ColorValue = `#${string}` | `$${string}`;','export type LayoutStyle = '+ts(c['layout'])+';','export type BoxStyle = '+ts(c['style'])+';','export type Direction = '+ ' | '.join(json.dumps(x) for x in DIRECTIONS)+';', 'export interface NodeBase { id: string; layer?: number; visible?: boolean; enabled?: boolean; focusable?: boolean; layout?: LayoutStyle; style?: BoxStyle; navigation?: Partial<Record<Direction,string>>; actions?: {activate?:string;back?:string}; }']
    names=[]
    for comp in c['components']:
        name=comp['name'].title().replace('-','')+'Node';names.append(name);lines.append('export type '+name+' = NodeBase & { component: '+json.dumps(comp['name'])+'; version: '+str(comp['version'])+'; props?: '+ts(comp['properties'])+'; bindings?: '+ts(object_schema({k:{'type':'string'} for k in comp['bindings']}))+'; children?: '+('ScreenNode[]' if comp['children'] else '[]')+' };')
    lines+=['export type ScreenNode = '+' | '.join(names)+';', 'export interface ScreenDocument { format:"minpocket.screen"; version:1; id:string; registry:'+json.dumps(c['name'])+'; registry_version:'+str(c['version'])+'; registry_hash?:typeof REGISTRY_HASH; viewport:{width:number;height:number}; tokens?:Record<string,string>; assets?:Record<string,{path:string;width:number;height:number}>; initial_focus?:string; root:ContainerNode; }','export const REGISTRY_HASH = '+json.dumps(digest(c))+' as const;','export const COMPONENT_REGISTRY = '+canonical(c)+' as const;']
    return '\n'.join(lines)+'\n'
