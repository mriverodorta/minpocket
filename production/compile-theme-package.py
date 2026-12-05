#!/usr/bin/env python3
"""Compile a declarative SDK theme into its bounded runtime data file."""
import argparse,json,struct,zlib
from pathlib import Path
ROLES='background panel text muted accent focus_bg focus_text selected border track recess disabled success warning danger title scrim stripe surface light shadow graph_line graph_trace input_bg'.split()
METRICS='home_layout workspace_rail workspace_menu workspace_top workspace_row workspace_gap workspace_pad corner app_columns app_gap content_inset form_row form_pad panel_pad card_gap home_columns home_text_width header_height'.split()
MIN=[0,48,240,64,40,2,6,0,2,20,12,48,16,12,12,2,35,40]
MAX=[3,88,340,100,56,8,16,12,3,64,48,72,40,32,32,4,65,64]
def compile_theme(m):
 if set(m)-{'screens','assets','resources'}!={'format','id','name','colors','metrics','recommended'} or m['format']!=1 or type(m['id']) is not int or not 0<=m['id']<16:raise ValueError('Invalid theme identity')
 name=m['name'].encode('ascii')
 if not 0<len(name)<40 or not all(32<=c<127 for c in name):raise ValueError('Invalid theme name')
 if set(m['colors'])!=set(ROLES) or set(m['metrics'])!=set(METRICS) or set(m['recommended'])!={'font','icons'}:raise ValueError('Invalid theme fields')
 colors=[]
 for role in ROLES:
  v=m['colors'][role]
  if len(v)!=7 or v[0]!='#':raise ValueError('Expected RGB color')
  colors.append(int(v[1:],16))
 if colors[2]==colors[0] or colors[5]==colors[6] or colors[14]==colors[0] or (colors[14]>>16&255)<=max(colors[14]>>8&255,colors[14]&255):raise ValueError('Unreadable colors or non-red critical alert')
 metrics=[m['metrics'][k] for k in METRICS]
 if any(type(v) is not int or not a<=v<=b for v,a,b in zip(metrics,MIN,MAX)):raise ValueError('Invalid layout metric')
 font,icons=m['recommended']['font'],m['recommended']['icons']
 if type(font) is not int or type(icons) is not int or not 0<=font<38 or not 0<=icons<37:raise ValueError('Invalid font/icon recommendation')
 for value,base,key in [(font,6,'fonts'),(icons,5,'icon_sets')]:
  if value>=base and ((value-base)//2!=m['id'] or (value-base)%2>=len(m.get('resources',{}).get(key,[]))):raise ValueError('Recommendation must reference a built-in or bundled resource slot')
 body=name.ljust(40,b'\0')+struct.pack('<'+'I'*(len(colors)+len(metrics)+2),*colors,*metrics,font,icons)
 return struct.pack('<8sIIII',b'MPTHEME1',1,m['id'],24+len(body),zlib.crc32(body))+body
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('source',type=Path);p.add_argument('output',type=Path);a=p.parse_args();data=compile_theme(json.loads(a.source.read_text()));a.output.parent.mkdir(parents=True,exist_ok=True);a.output.write_bytes(data)
