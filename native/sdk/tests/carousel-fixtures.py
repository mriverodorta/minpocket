"""Reject invalid carousel properties and independently malformed records."""
import importlib.util,json,struct,sys,zlib
from pathlib import Path
root=Path(__file__).resolve().parents[3];spec=importlib.util.spec_from_file_location('layout',root/'production/compile-theme-layout.py');mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod)
m=json.loads((root/'native/sdk/examples/carousel.json').read_text());out=Path(sys.argv[1]);out.mkdir(exist_ok=True)
for fields in [{'item_spacing':0},{'item_width':0},{'item_height':1441},{'transition_ms':1001},{'width':'grow'},{'item_spacing':1},{'font':24},{'focus_width':400}]:
 x=json.loads(json.dumps(m));x['screens']['home']['root'].update(fields)
 try:mod.Compiler(4).compile(x)
 except ValueError:pass
 else:raise AssertionError(fields)
data=mod.Compiler(4).compile(m)
for name,field,value in [('zero-spacing',18,0),('zero-width',35,0),('oversize',35,1921),('duration',23,1001),('too-many',18,1)]:
 b=bytearray(data);struct.pack_into('<I',b,32+24+field*4,value);struct.pack_into('<I',b,28,zlib.crc32(b[32:]));(out/(name+'.mpl')).write_bytes(b)
print('Carousel compiler rejects eight invalid definitions; five malformed C fixtures generated')
