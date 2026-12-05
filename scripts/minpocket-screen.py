#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Validate screen documents or compile native tables; no runtime JSON dependency."""
from pathlib import Path
import argparse,json,sys
from screen_document import CATALOG,ROOT,ScreenError,catalog,read_json,normalize,native_c,registry_c,screen_schema,typescript

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--catalog',type=Path,default=CATALOG)
    commands=parser.add_subparsers(dest='command',required=True)
    r=commands.add_parser('registry');r.add_argument('--check',action='store_true');r.add_argument('--output-dir',type=Path)
    v=commands.add_parser('validate');v.add_argument('input',type=Path)
    b=commands.add_parser('compile');b.add_argument('input',type=Path);b.add_argument('--output',type=Path,required=True);b.add_argument('--symbol',default='mp_screen_document_default');b.add_argument('--normalized',type=Path)
    args=parser.parse_args()
    try:
        c=catalog(args.catalog)
        if args.command=='registry':
            outputs={ROOT/'native/screen/components.generated.c':registry_c(c),ROOT/'framework/screens/screen.schema.json':json.dumps(screen_schema(c),indent=2)+'\n',ROOT/'framework/screens/screen.generated.ts':typescript(c)}
            if args.catalog.resolve()!=CATALOG.resolve() and args.output_dir is None:raise ScreenError('Custom catalogs require --output-dir')
            if args.output_dir is not None:
                args.output_dir.mkdir(parents=True,exist_ok=True);outputs={args.output_dir/path.name:body for path,body in outputs.items()}
            for path,body in outputs.items():
                if args.check:
                    if not path.exists() or path.read_text()!=body:raise ScreenError(str(path)+': generated output is stale')
                else:path.write_text(body)
            print('Shared registry outputs match.' if args.check else 'Generated native registry, JSON Schema and TypeScript types.')
        else:
            d=normalize(read_json(args.input),c)
            if args.command=='compile':
                args.output.write_text(native_c(d,c,args.symbol))
                if args.normalized:args.normalized.write_text(json.dumps(d,indent=2,ensure_ascii=False)+'\n')
            print('Validated screen '+d['id'])
    except (OSError,ValueError,KeyError,TypeError) as error:
        parser.exit(1,str(error)+'\n')
if __name__=='__main__':main()
