#!/usr/bin/env python3
"""Fail closed on private paths, binaries, image assets and obvious credentials.

Inspect the Git index and non-ignored source files. Also inspect historical
blobs when commits exist. Findings print file names and rule IDs, never values.
"""
from pathlib import Path, PurePosixPath
import hashlib
import re
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[1]
TOP={'.gitignore','.gitattributes','.githooks','.github','README.md','LICENSE',
     'THIRD_PARTY.md','Makefile','native','boot','design','production','scripts','docs',
     'framework'}
# A single owner-approved documentation screenshot. Its exact bytes are pinned;
# this exception does not permit arbitrary PNGs or metadata under the same name.
APPROVED_MEDIA={'docs/images/minpocket-home.png':
 'd0d5cad63c5a0c593e9d2123008cab32e887db8a16837d1f0457415848f40874'}
# Owner-approved runtime binaries (2026-12-02): OFL UI fonts, compiled icon packs
# and MinPocket app banners. Exact bytes are pinned. Any other binary, or any
# change to these bytes, fails the audit. Each font must ship with its OFL notice.
APPROVED_BINARIES={
 'native/fonts/smooth/be-vietnam-pro.ttf':'3a092697c2e8c005e46ab787fb9b69398e81812cddc96f1d6fa1e8ae4e8d9418',
 'native/fonts/smooth/inter.ttf':'0b48cb82bf85725eec990de253ec3fe5af15f8972f816cda57b988ead49fe018',
 'native/fonts/smooth/noto-sans.ttf':'d3705b65420b060d463e5e8da4679b1875c8456b5aefbb322109c07e326c5e53',
 'native/fonts/smooth/roboto.ttf':'2db35e74989fa07898015790b555784097d67ddbfc45a2b7ee3e878313ba977b',
 'native/fonts/smooth/source-sans-3.ttf':'ff6ab980b8eebb26c896f32d36355cf97601fdd05858baa7bf5283be313acbc0',
 'native/icons/smooth/lucide.mpi':'6ebcd98db7c9b22c1e1ea0412d35087b4b3df79eb6d1f673d2381b9cb165d8e5',
 'native/icons/smooth/material.mpi':'797e70259652f34a4430a983a27f82a893a4e7189edf0a690d81cbc96844a0db',
 'native/icons/smooth/phosphor.mpi':'7b17b9e538ec6532945b090d58019f0999f0bf6a7ac70dbd944c7bbdb460f39b',
 'native/icons/smooth/tabler.mpi':'b59b32bec2f8b3e0c605c126fac2b9409f98f44e3aaa385fc61d1124003263e5',
 'native/apps/file-manager/folder-banner.mps':'5e5ca26ce4e4609e4768d99158653b07e5f5c93f4b158af63d1b35be909fadc9',
 'native/apps/file-manager/folder-icon.mps':'4809be3cb6f1911501f49c2ee8fff5732ceae8ddb10314969b2d678c265ef608',
 'native/apps/input-plus/banner.mps':'b99b8c1feaec79deab3002803429f091da6d8f5eee8d9fa4981f90fd9eca38d5',
 'native/scraper/banner.mps':'85f72cf963b3feaee4601e8df1fb02be501f9b59ae27db82e67963d7c36b2229',
 'native/scraper/icon.mps':'5446032b484792bdf5429cacbd067e26c72c8bfe6d1e1efb53b31ba04c959f9a',
}
APPROVED_MEDIA.update(APPROVED_BINARIES)
def required_notice(name):
 if name.endswith('.ttf'):return name[:-4]+'-OFL.txt'
 if name.endswith('.mpi'):return name[:-4]+'-LICENSE'
 return None
DENY_PARTS={'localdev','provisioning','research','experiments','concepts','screenshots',
            'games','.ssh','.impeccable','__pycache__','mp1-dev','firmware'}
DENY_NAMES={'authorized_keys','known_hosts','.DS_Store','sc.fr.env','home-art.h',
            'preview-art.h','background-art.h','preview-cards.h','screenscraper-build-auth.inc',
            'wpa.conf','wpa_supplicant.conf','clock-localtime','clock-timezone'}
DENY_SUFFIX=re.compile(r'\.(?:png|jpe?g|bmp|gif|webp|avif|svg|mp4|mov|img|fit|dtb|cpio|tar|zip|gz|xz|mps|mpa|mpi|mpt|mpl|ttf|otf|woff2?|bin|rgba|o|so|dylib|a|log|pem|key|pyc)(?:\.|$)',re.I)
PATTERNS={
 'private-key':re.compile(rb'(?m)^-----BEGIN (?:OPENSSH |RSA |EC |DSA |ENCRYPTED )?PRIVATE KEY-----'),
 'personal-path':re.compile(rb'/(?:Users|home)/[A-Za-z0-9_.-]+/'),
 'private-device-address':re.compile(rb'\b10\.10\.10\.[0-9]{1,3}\b'),
 'github-token':re.compile(rb'\b(?:gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{30,})\b'),
 'cloud-key':re.compile(rb'\b(?:AKIA|ASIA)[A-Z0-9]{16}\b'),
 'generated-application-auth':re.compile(rb'(?m)^/\* MINPOCKET PRIVATE APPLICATION AUTH'),
 'wpa-psk':re.compile(rb'(?im)^\s*psk\s*=\s*"?[^\s"$%<{]{8,}'),
 'literal-password':re.compile(rb'''(?im)^\s*(?:export\s+)?(?:SCREENSCRAPER_PASSWORD|SSPASSWORD|DEVPASSWORD|DEVID|DEBUGPASSWORD|DEVDEBUGPASSWORD|WIFI_PASSWORD|WPA_PSK|PASSWORD)\s*[:=]\s*['"]?[^\s'"$<{][^\r\n]{5,}'''),
}
ABI_BASELINE=re.compile(r'native/sdk/abi/lib[a-z0-9-]+\.so\.[0-9]+\.abi')
MAGIC=(b'\x7fELF',b'\x89PNG',b'\xff\xd8\xff',b'PK\x03\x04',b'\x1f\x8b',b'\xcf\xfa\xed\xfe',b'\xca\xfe\xba\xbe')
def path_rules(name):
 p=PurePosixPath(name);parts=p.parts
 if not parts or p.is_absolute() or '..' in parts or parts[0] not in TOP:return ['unexpected-path']
 if name in APPROVED_MEDIA:return []
 if parts[0]=='docs':return ['unapproved-documentation-asset']
 rules=[]
 if any(part in DENY_PARTS for part in parts):rules.append('private-directory')
 if p.name in DENY_NAMES and name!='native/tests/preview-cards.h':rules.append('private-asset-or-identity')
 if p.name.startswith('.screenscraper-auth-'):rules.append('generated-application-auth')
 if p.name=='.env' or '.env.' in p.name or p.name.endswith('.env'):rules.append('environment-file')
 # Text SDK ABI baselines keep their library name (libminpocket.so.1.abi); content is still checked.
 if DENY_SUFFIX.search(p.name) and not ABI_BASELINE.fullmatch(name):rules.append('binary-or-media-extension')
 return rules
def content_rules(data,name=''):
 if name in APPROVED_MEDIA:
  return [] if hashlib.sha256(data).hexdigest()==APPROVED_MEDIA[name] else ['approved-media-hash-mismatch']
 rules=[]
 if len(data)>1024*1024:rules.append('oversized-source')
 if data.startswith(MAGIC) or b'\0' in data:rules.append('binary-content')
 for name,pattern in PATTERNS.items():
  if pattern.search(data):rules.append(name)
 return rules
def git(*args):return subprocess.run(['git','-C',str(ROOT),*args],stdout=subprocess.PIPE,stderr=subprocess.PIPE)
def audit():
 indexed=git('ls-files','--cached','--stage','-z')
 failures=[];count=0
 if indexed.returncode==0:
  entries=[]
  for item in indexed.stdout.split(b'\0'):
   if not item:continue
   mode_blob,name=item.split(b'\t',1);mode,blob,stage=mode_blob.split()
   name=name.decode();data=git('cat-file','blob',blob.decode()).stdout;entries.append((name,data))
   if mode not in [b'100644',b'100755'] or stage!=b'0':failures.append((name,'symlink-submodule-or-conflict'))
   working=ROOT/name
   if working.is_symlink():failures.append((name,'working-tree-symlink'))
   elif working.is_file() and working.read_bytes()!=data:entries.append((name,working.read_bytes()))
  extra=git('ls-files','--others','--exclude-standard','-z').stdout
  for name in extra.split(b'\0'):
   if name:
    p=ROOT/name.decode()
    if p.is_symlink():failures.append((name.decode(),'symlink'))
    elif p.is_file():entries.append((name.decode(),p.read_bytes()))
 else:
  entries=[(str(p.relative_to(ROOT)),p.read_bytes()) for p in ROOT.rglob('*')
           if p.is_file() and not p.is_symlink() and not any(x in {'build','.git'} for x in p.relative_to(ROOT).parts)]
 present={name for name,_ in entries}
 for name in APPROVED_BINARIES:
  notice=required_notice(name)
  if name in present and notice and notice not in present:failures.append((name,'missing-license-notice'))
 for name,data in entries:
  count+=1
  failures.extend((name,rule) for rule in path_rules(name)+content_rules(data,name))
 history=git('rev-list','--objects','--all')
 historical=0
 if history.returncode==0:
  for line in history.stdout.decode().splitlines():
   fields=line.split(' ',1)
   if len(fields)!=2:continue
   blob,name=fields;kind=git('cat-file','-t',blob)
   if kind.stdout.strip()!=b'blob':continue
   historical+=1;data=git('cat-file','blob',blob).stdout
   failures.extend(('history:'+name,rule) for rule in path_rules(name)+content_rules(data,name))
 for name,rule in sorted(set(failures)):print(f'{rule}: {name}',file=sys.stderr)
 if failures:return 1
 print(f'Public-source audit passed: {count} files, {historical} historical blobs; no prohibited content found.')
 return 0
if __name__=='__main__':sys.exit(audit())
