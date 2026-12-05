"""Embed the /usr system image (system.erofs) in the 8 MiB window before, never inside, the two Home startup slots."""
from pathlib import Path
import gzip,hashlib,json,os,struct,sys
image,system=map(Path,sys.argv[1:3]);data=system.read_bytes();reserve=16*1024*1024;window=8*1024*1024
EROFS=struct.pack('<I',0xE0F5E1E2)
if len(data)>window:
 # Development images carry the USB tools and exceed the v1/v2 window; they boot from layout v3 `system_a` only
 # (boot/compose-v3.py reads system.erofs). The intermediate image keeps its empty window.
 record={'installed':False,'window_bytes':window,'system_image_bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),'layout':'v3 system_a only'}
 image.with_name('system-image-install.json').write_text(json.dumps(record,indent=2)+'\n');print(json.dumps(record));raise SystemExit(0)
if len(data)<2048 or data[1024:1028]!=EROFS:raise SystemExit('Not an EROFS system image')
with gzip.open(image,'rb') as src:
 prefix=src.read(16*1024*1024);assert prefix[512:520]==b'EFI PART'
 entries=struct.unpack_from('<Q',prefix,512+72)[0]*512;entry_size=struct.unpack_from('<I',prefix,512+84)[0]
 start,end=struct.unpack_from('<QQ',prefix,entries+entry_size+32);assert start==32768
 partition=(end-start+1)*512;offset=start*512+partition-reserve
 header=src.read(8);assert header[:4]==bytes.fromhex('d00dfeed');fit=struct.unpack_from('>I',header,4)[0];assert fit<=partition-reserve
suffix=image.with_name(image.name+'.system.tmp');before_hash=hashlib.sha256();after_hash=hashlib.sha256()
with gzip.open(image,'rb') as src,suffix.open('wb') as raw:
 os.fchmod(raw.fileno(),0o600)
 with gzip.GzipFile(fileobj=raw,mode='wb',filename='',mtime=0,compresslevel=6) as dst:
  remaining=offset
  while remaining:
   chunk=src.read(min(4*1024*1024,remaining));assert chunk;before_hash.update(chunk);dst.write(chunk);remaining-=len(chunk)
  previous=src.read(window);assert len(previous)==window
  assert not any(previous) or previous.startswith(b'MPAPP1\0\0') or previous[1024:1028]==EROFS, 'Refusing to replace an unknown boot-partition region'
  dst.write(data+bytes(window-len(data)))
  while chunk:=src.read(4*1024*1024):after_hash.update(chunk);dst.write(chunk)
with gzip.open(suffix,'rb') as src:
 check=hashlib.sha256();remaining=offset
 while remaining:
  chunk=src.read(min(4*1024*1024,remaining));assert chunk;check.update(chunk);remaining-=len(chunk)
 assert check.digest()==before_hash.digest();actual=src.read(window);assert actual[:len(data)]==data and not any(actual[len(data):]);check=hashlib.sha256()
 while chunk:=src.read(4*1024*1024):check.update(chunk)
 assert check.digest()==after_hash.digest()
suffix.replace(image)
record={'installed':True,'offset':offset,'window_bytes':window,'system_image_bytes':len(data),'sha256':hashlib.sha256(data).hexdigest(),'prefix_and_suffix_preserved':True,'home_startup_slots_preserved':True}
image.with_name('system-image-install.json').write_text(json.dumps(record,indent=2)+'\n');print(json.dumps(record))
