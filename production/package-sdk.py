"""Export a neutral developer SDK, without private files, firmware, or artwork."""
from pathlib import Path
import argparse,gzip,io,json,tarfile
p=argparse.ArgumentParser();p.add_argument('output',type=Path);p.add_argument('library',type=Path);p.add_argument('--ui-library',type=Path);a=p.parse_args();root=Path(__file__).resolve().parent.parent;native=root/'native';files={}
for source in (native/'sdk').rglob('*'):
    if source.is_file() and '__pycache__' not in source.parts and 'build' not in source.parts:
        files['src/native/sdk/'+str(source.relative_to(native/'sdk'))]=source.read_bytes()
for name in ['crc32.h','graphics/protocol.h','graphics/upload-stage.h','box-blur.h','ui.c','ui.h','scene.c','scene.h','style.h','vendor/clay/clay.h','vendor/clay/LICENSE.md','vendor/clay/MINPOCKET-PATCHES.md','session/protocol.h','font.c','font.h','font-smooth.inc','style-resources.inc','font-resource-check.inc','vendor/stb/stb_truetype.h','icons/identities.generated.h','icons/semantics.json','icons/README.md','apps/file-manager/icons.h','pixel.h','pixel-span.h','library-paths.h','button-prompts.h','button-prompts-extended.h','pixelarticons-font.generated.h','vendor/pixelarticons/LICENSE','text-wrap.h','fonts/monogram/monogram-data.h','fonts/monogram/upstream-credits.txt','APP-SDK.md','SESSION.md','apps/platform/README.md','apps/platform/IMPLEMENTATION.md','apps/platform/manifest.schema.json']:
    files['src/native/'+name]=(native/name).read_bytes()
for directory in ['fonts/smooth','icons/smooth','icons/sources','themes']:
    for path in (native/directory).rglob('*'):
        if path.is_file():files['src/native/'+str(path.relative_to(native))]=path.read_bytes()
for header in ['minpocket-startup-cache.h','minpocket-runtime-image.h','minpocket-media.h','minpocket-worker.h','minpocket-style.h','minpocket-font.h','minpocket-theme.h']:
    files['include/'+header]=(native/'sdk/include'/header).read_bytes()
for name in ['compile-theme-package.py','compile-theme-layout.py','theme-tool.py','theme-resources.py','theme-svg.cjs']:
    files['src/production/'+name]=(root/'production'/name).read_bytes()
files['src/design/compile-style-icons.cjs']=(root/'design/compile-style-icons.cjs').read_bytes()
files['STARTUP.md']=(native/'sdk/STARTUP.md').read_bytes()
files['RUNTIME-IMAGES.md']=(native/'sdk/RUNTIME-IMAGES.md').read_bytes()
files['examples/startup.c']=(native/'sdk/examples/startup.c').read_bytes()
files['examples/runtime-image.c']=(native/'sdk/examples/runtime-image.c').read_bytes()
files['examples/media.c']=(native/'sdk/examples/media.c').read_bytes()
files['examples/video.c']=(native/'sdk/examples/video.c').read_bytes()
files['examples/gallery.c']=(native/'sdk/examples/gallery.c').read_bytes()
files['examples/charging-screen.c']=(native/'sdk/examples/charging-screen.c').read_bytes()
files['examples/worker-job.c']=(native/'sdk/examples/worker-job.c').read_bytes()
files['src/scripts/pack-startup-cache.c']=(root/'scripts/pack-startup-cache.c').read_bytes()
for source in (native/'vendor/lz4').iterdir():
    if source.is_file():files['src/native/vendor/lz4/'+source.name]=source.read_bytes()
files['include/minpocket.h']=(native/'sdk/include/minpocket.h').read_bytes();files['lib/libminpocket.so.1']=a.library.read_bytes();files['COPYING']=(native/'sdk/COPYING').read_bytes();files['README.md']=(native/'sdk/README.md').read_bytes()
ui_library=a.ui_library or a.library.with_name('libminpocket-ui.so.1')
if ui_library.is_file():
    files['include/minpocket-keyboard.h']=(native/'sdk/include/minpocket-keyboard.h').read_bytes()
    files['include/minpocket-picker.h']=(native/'sdk/include/minpocket-picker.h').read_bytes()
    for header in ['minpocket-scene.h','minpocket-gallery.h','minpocket-document.h','minpocket-appearance.h','minpocket-components.h','minpocket-layout.h','minpocket-motion.h','minpocket-controls.h','minpocket-keyboard-settings.h','minpocket-controllers.h']:
        files['include/'+header]=(native/'sdk/include'/header).read_bytes()
    files['include/minpocket-clay.h']=(native/'vendor/clay/clay.h').read_bytes()
    files['include/minpocket-ui.h']=(native/'sdk/include/minpocket-ui.h').read_bytes()
    files['lib/libminpocket-ui.so.1']=ui_library.read_bytes()
    files['lib/pkgconfig/minpocket-ui.pc']=(native/'sdk/minpocket-ui.pc.in').read_text().replace('@PREFIX@','${pcfiledir}/../..').encode()
elif a.ui_library:
    p.error('The UI shared library does not exist')
files['lib/pkgconfig/minpocket.pc']=(native/'sdk/minpocket.pc.in').read_text().replace('@PREFIX@','${pcfiledir}/../..').encode()
files['build-info.json']=(json.dumps({'sdk_release':'1.14.0-r2','ui_release':'1.29.0-r1','abi':1,'target':'aarch64-unknown-linux-musl','buildroot':'2025.02.19','gcc':'13.4.0','musl':'1.2.6','python':'3.12.15','lua':'5.4.8','rust_example_compiler':'1.96.1','display':[960,720],'pixel_format':'0x00RRGGBB','license':'GPL-2.0-only'},indent=2)+'\n').encode()
a.output.parent.mkdir(parents=True,exist_ok=True)
with a.output.open('wb') as f,gzip.GzipFile(fileobj=f,mode='wb',filename='',mtime=0) as gz,tarfile.open(fileobj=gz,mode='w') as tar:
    for name,body in sorted(files.items()):
        info=tarfile.TarInfo('minpocket-sdk-1/'+name);info.size=len(body);info.mode=0o644;info.mtime=0;tar.addfile(info,io.BytesIO(body))
    for name in ['libminpocket.so','libminpocket-ui.so']:
        if 'lib/'+name+'.1' in files:
            alias=tarfile.TarInfo('minpocket-sdk-1/lib/'+name);alias.type=tarfile.SYMTYPE;alias.linkname=name+'.1';alias.mode=0o777;tar.addfile(alias)
print(a.output)
