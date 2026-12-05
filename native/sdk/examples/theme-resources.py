#!/usr/bin/env python3
"""Create and compile a complete synthetic theme with bundled SDK resources."""
import importlib.util
import json
import shutil
import sys
from pathlib import Path
root=Path(__file__).resolve().parents[3]
out=Path(sys.argv[1]);source=out/'source';source.mkdir(parents=True,exist_ok=True)
shutil.copy2(root/'native/fonts/smooth/inter.ttf',source/'text.ttf')
shutil.copy2(root/'native/fonts/smooth/inter-OFL.txt',source/'OFL.txt')
(source/'icon-license.txt').write_text('SPDX-License-Identifier: GPL-2.0-only\nSynthetic example icon. See SDK COPYING.\n')
(source/'star.svg').write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 48 48"><path fill="white" d="M24 3L30 17L45 18L34 29L37 44L24 36L11 44L14 29L3 18L18 17Z"/></svg>')
m=json.loads((root/'native/themes/0.json').read_text());m['id']=10;m['name']='Resource Example'
m['resources']={'fonts':[{'name':'Example - Inter','file':'text.ttf','license':'OFL.txt'}], 'icon_sets':[{'name':'Example - Star','fallback':'lucide','mapping':{'star':{'file':'star.svg'}},'license':'icon-license.txt'}], 'icons':{'brand':{'file':'star.svg','mask':True}}}
m['recommended']={'font':26,'icons':25}
(source/'theme.json').write_text(json.dumps(m,indent=2)+'\n')
spec=importlib.util.spec_from_file_location('theme_tool',root/'production/theme-tool.py');tool=importlib.util.module_from_spec(spec);spec.loader.exec_module(tool)
print(tool.compile(source/'theme.json',out/'compiled'))
