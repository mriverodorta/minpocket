"""Package first-party clients as ordinary .app ZIPs, not special SDK executables.

OUT holds the system packages seeded from the /usr image (diagnostics only, when enabled) and system.json.
Regular apps (Scraper since 1.4.0) are written to OUT/../apps and install like any other app."""
from pathlib import Path
import hashlib,json,os,stat,struct,sys,zipfile,zlib
root,out=map(Path,sys.argv[1:3]);out.mkdir(parents=True,exist_ok=True);packages=[]
scraper_art = Path(__file__).resolve().parents[1] / 'native' / 'scraper'
def icon():
 w,h=240,144;colors=[0x24283b,0x414868,0xc0caf5,0x7dcfff]+[0]*252
 pixels=bytes(3 if 65<x<175 and 48<y<96 else 2 if 40<x<200 and 28<y<116 else 1 for y in range(h) for x in range(w));body=struct.pack('<256I',*colors)+pixels
 return struct.pack('<8sIIII',b'MPART1\0\0',w,h,len(body),zlib.crc32(body))+body
def worker_files(root):
 """The trusted ScreenScraper worker, stored inside Scraper.app. Since 1.3.4 it links the shared system
 libraries in /usr/lib (one copy each, production/pack-system-image.py); appctl starts APP_ROOT/worker
 directly (native/scraper/bootstrap.c)."""
 return [('worker',(root/'opt/minpocket-apps/scraper-worker').read_bytes(),0o755)]
SCRAPER='org.minpocket.scraper'  # T075: was 'scraper' before 1.6.0 (native/app-policy.h)
apps=[(SCRAPER,'ScreenScraper','scraper-app','ui',False)]
diagnostics=[
 ('tasks','Background tasks','tasks-app','ui',False),
 ('test-emulator','Emulator diagnostic','tasks-app','emulator',False),
 ('test-emulator2','Second emulator diagnostic','tasks-app','emulator',False),
 ('test-worker','Worker diagnostic','tasks-app','ui',True),
]
if os.environ.get('MP1_INCLUDE_DIAGNOSTIC_APPS')=='1':
 apps.extend(diagnostics)
else:
 for identity,*_ in diagnostics:
  (out/(identity+'.app')).unlink(missing_ok=True)
for identity,name,binary,kind,bg_audio in apps:
 m={'format':1,'id':identity,'name':name,'version':'1.1.4','target':'minpocket-aarch64-musl-v1','kind':kind,'entry':{'path':'app'},'requires':{'base':1,'minpocket-sdk':1},'background':True,'color':'#414868','icon':'icon.mps','integration':{'display':'minpocket-v1','audio':'minpocket-v1','tray':True,'events':True,'watch':True,'schedule':True,'library_read':True,'background_audio':bg_audio}}
 if identity == SCRAPER:
  # 1.3.0: the package carries its own worker and private libraries (no system tooling).
  # 1.3.1: same, rebuilt with the ScreenScraper application key (MP_SCREENSCRAPER_AUTH_FILE).
  # 1.3.2: rebuilt against SDK 1.7.0-r3 and UI 1.22.3-r5. Bump this whenever the SDK or UI release changes,
  # because the system release refuses a same-version package with different content.
  # 1.3.3: the embedded application key is now deterministic (scripts/screenscraper-auth.py), so
  # rebuilds with unchanged inputs keep the same package identity.
  # 1.3.4: no private libraries; the worker and app link the shared /usr/lib copies, and the CA store is
  # /etc/ssl/certs/ca-certificates.crt (the /usr system image replaced the platform bundle).
  # 1.3.5: the worker is declared in the manifest ("worker").
  # 1.4.0: a regular app (not shipped in the OS image); the worker runs as the app user.
  # 1.4.1: MPART3 icon with a transparent background (T105).
  # 1.4.2: requests the "video-normalized" media (the old "video-normalisee" name got NOMEDIA, so no video was ever
  # downloaded); Home previews play Media/<id>/video-normalized-<region>.mp4 (T099). SDK 1.9.0, UI 1.24.0.
  # 1.4.3: a failed request records the curl error or HTTP status (ss_context.failure); "Account unavailable" shows
  # it and screenscraper.log logs it (T108: the DHCP resolver was unreadable for the worker, reported only as
  # "Cannot connect").
  # 1.5.0: a scrape is a background job (T109, minpocket-worker.h). The worker links libminpocket, keeps the job
  # running after the app closes (the app no longer sends QUIT while scraping) and Y in the task manager stops it.
  # SDK 1.10.0-r1, UI 1.25.0-r1.
  # 1.5.1: reopened while its job runs, the app opens on the progress page (Back -> start page).
  # 1.5.2: a listed media region the service does not serve (200 text answer, 404) falls back to the next region,
  # and a failed download no longer withholds the game's other artwork and description (Mega Man X2 showed only
  # its video). screenscraper.log records each unavailable or failed media download.
  # 1.5.3 (T111/T112): request the media parameter of ScreenScraper's listed url (a region can alias another:
  # Mega Man X2 sstitle us -> sstitle(wor)); files are written unnamed (O_TMPFILE) so a stopped job leaves no .part.
  # 1.6.0 (T075): app ID org.minpocket.scraper like the other first-party apps (file org.minpocket.scraper.app).
  # Installing it retires the old "scraper" app and moves its state; it needs an OS whose appctl knows the rename
  # (UI 1.28.0-r3 or later, see runtime_minimums). There is no fallback to 1.5.x across the rename.
  # 1.6.1 (T122): a job end removes ss3-* artwork that no catalog record references (old rescrape generations).
  m.update(version='1.6.1', banner='banner.mps', worker='worker')
  m['requires']['minpocket-ui']=1
  # UI 1.28.0-r3 ships in the same OS build as the appctl rename step, so older systems refuse 1.6.0 instead of
  # installing it next to the old app.
  m['runtime_minimums']={'minpocket-sdk':'1.10.0-r1','minpocket-ui':'1.28.0-r3'}
  artwork = [(name, (scraper_art / name).read_bytes(), 0o644) for name in ('icon.mps', 'banner.mps')]
  artwork.append(('licenses/Clay.txt',(scraper_art.parent/'vendor/clay/LICENSE.md').read_bytes(),0o644))
  artwork.extend(worker_files(root))
 else:
  artwork = [('icon.mps', icon(), 0o644)]
 regular=identity==SCRAPER
 target=out.parent/'apps' if regular else out
 target.mkdir(parents=True,exist_ok=True)
 path=target/(identity+'.app')
 with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
  for filename,data,mode in [('manifest.json',json.dumps(m,sort_keys=True,indent=2).encode(),0o644),('app',(root/'opt/minpocket-apps'/binary).read_bytes(),0o755),*artwork]:
   info=zipfile.ZipInfo(filename,(2026,1,1,0,0,0));info.create_system=3;info.external_attr=(stat.S_IFREG|mode)<<16;info.compress_type=zipfile.ZIP_DEFLATED;z.writestr(info,data)
 if regular:continue
 packages.append({'id':identity,'version':m['version'],'file':path.name,'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),'runtime':False})
# OS runtimes (SDK, UI, style, themes, shell, zlib) are part of the /usr system image, not packages.
(out/'system.json').write_text(json.dumps({'packages':packages},indent=2)+'\n');print(json.dumps({'apps':len(apps)}))
