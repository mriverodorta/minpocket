#!/usr/bin/env python3
"""Compile declarative SDK screen trees; never compile launcher code."""
import argparse,json,struct,zlib,re
from pathlib import Path
ROLES='background panel text muted accent focus_bg focus_text selected border track recess disabled success warning danger title scrim stripe surface light shadow graph_line graph_trace input_bg'.split()
KINDS='column row overlay panel text image icon collection button component spacer slider switch field progress setting carousel shelf preload'.split()
P='kind id parent bind text action back visible w_mode w h_mode h x y pad_l pad_r pad_t pad_b gap align_x align_y bg fg font radius columns rows fit flags up down left right always lines focus_w focus_h focus_fg focus_bg border border_width text_align empty fade_l fade_r fade_t fade_b opacity'.split()
NONE=0xffffffff
class Compiler:
 def __init__(self,identity):self.identity=identity;self.nodes=[];self.screens=[];self.pool=bytearray(b'\0');self.strings={'':0};self.ids={};self.edges=[];self.actions=[];self.expanded=0
 def string(self,s,limit=1023):
  if not isinstance(s,str) or '\0' in s or len(s.encode())>limit:raise ValueError('Invalid or oversized text')
  if s not in self.strings:self.strings[s]=len(self.pool);self.pool.extend(s.encode()+b'\0')
  if len(self.pool)>16384:raise ValueError('String pool exceeds 16 KiB')
  return self.strings[s]
 def integer(self,v,lo,hi):
  if type(v) is not int or not lo<=v<=hi:raise ValueError(f'Expected integer {lo}..{hi}: {v!r}')
  return v
 def color(self,v):
  if v is None:return NONE
  if v in ROLES:return ROLES.index(v)
  if isinstance(v,str) and re.fullmatch('#[0-9a-fA-F]{6}',v):return 0x1000000|int(v[1:],16)
  raise ValueError('Invalid color role')
 def dimension(self,v):
  if v=='grow':return 1,0
  if v=='fit':return 2,0
  if isinstance(v,str) and re.fullmatch(r'(?:100|[0-9]{1,2})(?:\.[0-9]{1,2})?%',v):
   n=round(float(v[:-1])*100)
   if n>10000:raise ValueError('Percentage exceeds 100%')
   return 3,n
  return 0,self.integer(v,0,8192)
 def node(self,m,parent,screen,depth=0,in_item=False,multiplier=1):
  allowed={'type','id','bind','text','on','visible','unless','width','height','x','y','padding','gap','align_x','align_y','background','color','font','radius','columns','rows','fit','focus','wrap','position','clip','edit','scroll','navigation','lines','focus_width','focus_height','focus_color','focus_background','border','border_width','text_align','empty','fade_left','fade_right','fade_top','fade_bottom','opacity','children','item_width','item_height','item_spacing','transition_ms','focus_percent','anchor','border_when','mask','opacity_from','layer','overflow','anchor_y','background_opacity','border_position','reserve_lines','fit_rows'}
  if not isinstance(m,dict) or set(m)-allowed:raise ValueError('Unknown node fields')
  if depth>=24 or len(self.nodes)>=256:raise ValueError('Tree depth/node limit exceeded')
  kind=m.get('type');identity=m.get('id')
  if kind not in KINDS or not isinstance(identity,str) or not re.fullmatch('[A-Za-z][A-Za-z0-9_.-]{0,62}',identity):raise ValueError('Invalid component type or identifier')
  if identity in self.ids:raise ValueError('Duplicate node identifier: '+identity)
  if kind=='carousel':
   if set(m)&{'font','gap','focus_width','focus_height','columns','rows'}:raise ValueError('Carousel uses item size, spacing and transition fields')
   iw=self.integer(m.get('item_width',300),1,1920);ih=self.integer(m.get('item_height',720),1,1440)
   spacing=self.integer(m.get('item_spacing',231),1,1920);duration=self.integer(m.get('transition_ms',250),0,1000)
   width=self.integer(m.get('width',960),1,8192);height=self.integer(m.get('height',720),1,8192)
   if (width+iw+spacing-1)//spacing+1>16:raise ValueError('Carousel exceeds 16 visible items')
   m=dict(m,width=width,height=height)
  elif kind=='shelf':
   if set(m)&{'font','gap','radius','columns','rows','focus_width','focus_height'}:raise ValueError('Shelf uses item sizes, spacing, scale and transition fields')
   iw=self.integer(m.get('item_width',224),1,1920);ih=self.integer(m.get('item_height',160),1,1440)
   spacing=self.integer(m.get('item_spacing',248),1,1920);duration=self.integer(m.get('transition_ms',220),0,1000)
   scale=self.integer(m.get('focus_percent',108),100,128)
  elif kind=='column' and m.get('scroll')=='focus-start':
   duration=self.integer(m.get('transition_ms',220),0,1000)
  elif set(m)&{'item_width'  ,'item_height','item_spacing','transition_ms'}:raise ValueError('Carousel fields require carousel type')
  if kind=='preload':
   self.integer(m.get('columns',2),1,8);m=dict(m,columns=m.get('columns',2))
   if in_item:raise ValueError('Preload cannot appear inside an item template')
  index=len(self.nodes);self.ids[identity]=(index,screen);n=[0]*48;n[2]=parent;n[21]=n[37]=n[38]=n[39]=NONE;n[29:33]=[NONE]*4;n[22]=2;n[23]=21;n[25]=n[26]=1;n[34]=2;n[47]=255
  def setp(k,v):n[P.index(k)]=v
  setp('kind',KINDS.index(kind)+1);setp('id',self.string(identity,63));setp('bind',self.string(m.get('bind',''),95));setp('text',self.string(m.get('text','')))
  on=m.get('on',{})
  if not isinstance(on,dict) or set(on)-{'accept','back'}:raise ValueError('Invalid actions')
  for key,prop in [('accept','action'),('back','back')]:
   action=on.get(key,'');setp(prop,self.string(action,95));self.actions.append((screen,action))
  if 'visible' in m and 'unless' in m:raise ValueError('Use either visible or unless')
  setp('visible',self.string(m.get('visible',m.get('unless','')),95))
  default_size='grow' if kind in ('row','column','overlay','panel','collection','component','shelf') else 'fit'
  for k in ('width','height'):
   mode,value=self.dimension(m.get(k,default_size));setp('w_mode' if k=='width' else 'h_mode',mode);setp('w' if k=='width' else 'h',value)
  for k in ('x','y'):setp(k,self.integer(m.get(k,0),-8192,8192)&NONE)
  padding=m.get('padding',0)
  if type(padding) is int:padding=[padding]*4
  if not isinstance(padding,list) or len(padding)!=4:raise ValueError('Padding is [left,right,top,bottom]')
  for k,v in zip(('pad_l','pad_r','pad_t','pad_b'),padding):setp(k,self.integer(v,0,512))
  for k,default,lo,hi in [('gap',0,0,512),('font',21,8,112),('radius',0,0,128),('columns',1,1,8),('rows',1,1,12),('lines',2,1,12),('focus_width',0,0,8192),('focus_height',0,0,8192),('border_width',0,0,16),('opacity',255,0,255)]:
   setp({'focus_width':'focus_w','focus_height':'focus_h'}.get(k,k),self.integer(m.get(k,default),lo,hi))
  if n[25]*n[26]>64:raise ValueError('Collection exceeds 64 visible items')
  for k in ('align_x','align_y','text_align'):
   v=m.get(k,'start')
   if v not in ('start','center','end'):raise ValueError('Invalid alignment')
   setp(k,('start','center','end').index(v))
  for k,prop,default in [('background','bg',None),('color','fg','text'),('focus_color','focus_fg',None),('focus_background','focus_bg',None),('border','border',None)]:setp(prop,self.color(m.get(k,default)))
  fit=m.get('fit','cover')
  if fit not in ('cover','contain','stretch','cover-pixels'):raise ValueError('Invalid image fit')
  setp('fit',('cover','contain','stretch','cover-pixels').index(fit));setp('empty',self.string(m.get('empty','')))
  for k,prop in [('fade_left','fade_l'),('fade_right','fade_r'),('fade_top','fade_t'),('fade_bottom','fade_b')]:setp(prop,self.integer(m.get(k,0),0,100))
  flags=128 if in_item else 0
  for k,bit,default in [('focus',1,kind in ('collection','carousel','shelf','button','field','switch','slider')),('wrap',2,False),('clip',8,True),('edit',16,False)]:
   v=m.get(k,default)
   if type(v) is not bool:raise ValueError('Expected boolean '+k)
   if v:flags|=bit
  if in_item and flags&1:raise ValueError('Item templates inherit collection focus; set focus:false')
  if m.get('position','flow') not in ('flow','absolute'):raise ValueError('Invalid position')
  if m.get('position')=='absolute':flags|=4
  if m.get('scroll','page') not in ('page','follow','focus-start'):raise ValueError('Invalid scrolling')
  if m.get('scroll') in ('follow','focus-start'):flags|=32
  if 'unless' in m:flags|=64
  anchor=m.get('anchor','start')
  if anchor not in ('start','last-line') or (anchor=='last-line' and kind!='text'):raise ValueError('Invalid text anchor')
  if anchor=='last-line':flags|=256
  if m.get('border_when','always') not in ('always','focused'):raise ValueError('Invalid border visibility')
  if m.get('border_when')=='focused':flags|=512
  if m.get('mask','edges') not in ('edges','curved'):raise ValueError('Invalid image mask')
  if m.get('mask')=='curved':
   if kind!='image' or n[P.index('fade_l')]>90 or n[P.index('fade_b')]>40:raise ValueError('Invalid curved mask')
   flags|=1024
  if 'opacity_from' in m:
   if 'empty' in m:raise ValueError('Opacity binding and empty message share one optional field')
   flags|=2048;setp('empty',self.string(m['opacity_from'],95))
  if m.get('scroll')=='focus-start' and kind!='column':raise ValueError('Focus-start scrolling requires a column')
  if m.get('overflow','ellipsis') not in ('ellipsis','sentence','clip'):raise ValueError('Invalid text overflow')
  if m.get('overflow')=='sentence':flags|=4096
  if m.get('overflow')=='clip':flags|=16384
  if 'layer' in m:
   if kind in ('collection','carousel','shelf') or 'columns' in m:raise ValueError('Layers belong on containers or leaves')
   flags|=8192;setp('columns',self.integer(m['layer'],0,30000))
  if m.get('anchor_y','top') not in ('top','bottom'):raise ValueError('Invalid vertical anchor')
  if m.get('anchor_y')=='bottom':flags|=32768
  if 'background_opacity' in m:
   if kind in ('image','icon') or 'fit' in m:raise ValueError('Background opacity belongs on other components')
   flags|=65536;setp('fit',self.integer(m['background_opacity'],0,255))
  if m.get('border_position','inside') not in ('inside','outside'):raise ValueError('Invalid border position')
  if m.get('border_position')=='outside':flags|=131072
  # Fit-height text keeps the height of all `lines` lines, so an empty value does not move later siblings.
  if not isinstance(m.get('reserve_lines',False),bool):raise ValueError('Invalid reserved lines')
  if m.get('reserve_lines'):
   if kind!='text' or m.get('height')!='fit' or anchor=='last-line':raise ValueError('Reserved lines need fit-height start-anchored text')
   flags|=262144
  # T097: a `fit_rows` collection is a vertically scrolling list. Its item template has a fixed height, and the list
  # shows as many rows as fit in the height its layout gives it (at most `rows`), so a footer or other sibling that
  # takes space removes whole rows instead of shrinking them.
  if not isinstance(m.get('fit_rows',False),bool):raise ValueError('Invalid fit_rows')
  if m.get('fit_rows'):
   kids=m.get('children',[])
   if kind!='collection' or len(kids)!=1 or not isinstance(kids[0],dict) or type(kids[0].get('height')) is not int or kids[0]['height']<1:raise ValueError('fit_rows needs a collection with one fixed-height item template')
   flags|=524288
  setp('flags',flags)
  nav=m.get('navigation',{})
  if not isinstance(nav,dict) or set(nav)-{'up','down','left','right'}:raise ValueError('Invalid navigation')
  for direction,target in nav.items():
   always=False
   if isinstance(target,dict):
    if set(target)-{'target','when'} or target.get('when','edge') not in ('edge','always'):raise ValueError('Invalid navigation edge')
    always=target.get('when')=='always';target=target.get('target')
   if not isinstance(target,str):raise ValueError('Invalid focus target')
   self.edges.append((index,direction,target,screen));n[33]|=(1<<('up','down','left','right').index(direction)) if always else 0
  children=m.get('children',[])
  if not isinstance(children,list):raise ValueError('Children must be an array')
  if kind in ('text','image','icon','spacer','switch','slider','field','progress','setting','component') and children:raise ValueError('Leaf components cannot contain children')
  if kind in ('collection','carousel','shelf') and in_item:raise ValueError('Nested collections require separate bound sources')
  if kind=='preload' and any(not isinstance(c,dict) or c.get('type')not in ('text','image') or type(c.get('width')) is not int or (type(c.get('height')) is not int and not(c.get('type')=='text' and c.get('height')=='fit')) for c in children):raise ValueError('Preload requires fixed-width text/image children; text height can fit content')
  if kind in ('collection','carousel','shelf','preload') and not children:raise ValueError('Collections require an item template')
  if kind=='carousel':
   n[P.index('focus_w')]=iw;n[P.index('focus_h')]=ih;n[P.index('gap')]=spacing;n[P.index('font')]=duration
  if kind=='shelf':
   n[P.index('columns')]=iw;n[P.index('rows')]=ih;n[P.index('gap')]=spacing;n[P.index('font')]=duration;n[P.index('radius')]=scale
  if kind=='column' and m.get('scroll')=='focus-start':n[P.index('font')]=duration
  self.nodes.append(n);self.expanded+=multiplier*(1+(2+n[26]+n[25]*n[26] if kind=='collection' else 16 if kind in ('carousel','shelf') else 0)+(1 if flags&131072 else 0)+(1 if kind=='column' and flags&32 else 0))
  if self.expanded>2048:raise ValueError('Expanded Clay element budget exceeded')
  for child in children:self.node(child,index,screen,depth+1,in_item or kind in ('collection','carousel','shelf','preload'),multiplier*(16 if kind in ('carousel','shelf') else n[25]*n[26]) if kind in ('collection','carousel','shelf') else multiplier)
  return index
 def compile(self,m):
  if not isinstance(m,dict) or set(m)-{'format','id','name','colors','metrics','recommended','screens','assets','resources'} or m.get('format')!=1:raise ValueError('Invalid theme document')
  self.integer(m.get('id'),0,15);screens=m.get('screens')
  if not isinstance(screens,dict) or not 1<=len(screens)<=32:raise ValueError('Expected 1..32 named screens')
  for number,(name,screen) in enumerate(screens.items()):
   if not re.fullmatch('[A-Za-z][A-Za-z0-9_.-]{0,62}',name) or not isinstance(screen,dict) or set(screen)-{'focus','background','root'}:raise ValueError('Invalid screen')
   root=self.node(screen['root'],NONE,number);self.screens.append([self.string(name,63),root,screen.get('focus',''),self.color(screen.get('background','background')),0,0])
  for index,direction,target,screen in self.edges:
   if target=='auto':value=NONE
   elif target=='none':value=NONE-1
   elif target in self.ids and self.ids[target][1]==screen and self.nodes[self.ids[target][0]][28]&1:value=self.ids[target][0]
   else:raise ValueError('Unknown or non-focusable target: '+target)
   self.nodes[index][P.index(direction)]=value
  for screen,action in self.actions:
   if action.startswith('focus:'):
    target=action[6:]
    if target not in self.ids or self.ids[target][1]!=screen or not self.nodes[self.ids[target][0]][28]&1:raise ValueError('Invalid focus action')
   elif action.startswith('screen:') and action[7:] not in screens:raise ValueError('Invalid screen action')
   elif action and not re.fullmatch('[A-Za-z$][A-Za-z0-9_.$:-]{0,94}',action):raise ValueError('Invalid semantic action')
  for number,s in enumerate(self.screens):
   target=s[2]
   if target not in self.ids or self.ids[target][1]!=number or not self.nodes[self.ids[target][0]][28]&1:raise ValueError('Screen needs a focusable initial node')
   s[2]=self.ids[target][0]
  body=b''.join(struct.pack('<6I',*s) for s in self.screens)+b''.join(struct.pack('<48I',*n) for n in self.nodes)+bytes(self.pool)
  data=struct.pack('<8s6I',b'MPSCENE1',1,self.identity,len(self.screens),len(self.nodes),len(self.pool),zlib.crc32(body))+body
  if len(data)>128*1024:raise ValueError('Theme screen data exceeds 128 KiB')
  return data
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('source',type=Path);p.add_argument('output',type=Path);a=p.parse_args();m=json.loads(a.source.read_text());data=Compiler(m['id']).compile(m);a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_bytes(data)
