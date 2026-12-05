#!/bin/sh
# T046 install review: appctl inspect/pending/install-checked (tests/app-install-review.c). Runs as root inside the
# production builder with the Buildroot volume:
#   docker run --rm --network none -v minpocket-buildroot-2025.02.19:/work:ro -v "$PWD/native:/n:ro" \
#     minpocket-production-builder:2025.02.19 sh /n/apps/platform/check-install-review.sh
set -eu
N=${N:-/n}; H=${MP_BUILDROOT_HOST:-/work/output/host}; S=$H/aarch64-buildroot-linux-musl/sysroot
out=$(mktemp -d); chmod 755 "$out"
fixture=$out/fixture; mkdir -p "$fixture/data/Apps" "$fixture/data/System/RuntimePacks" "$fixture/private" "$fixture/bad"
python3 - "$fixture" <<'EOF'
import json, sys, zipfile
root = sys.argv[1]
def bundle(name, files):
    with zipfile.ZipFile(name, 'w') as z:
        for path, body in files.items():
            z.writestr(path, json.dumps(body) if isinstance(body, dict) else body)
def app(id, name, version, requires, minimums=None, interpreter=None):
    m = {"format": 1, "id": id, "name": name, "version": version, "target": "minpocket-aarch64-musl-v1",
         "kind": "cli", "entry": {"path": "launch.py"}, "requires": requires}
    if minimums: m["runtime_minimums"] = minimums
    if interpreter: m["entry"]["interpreter"] = interpreter
    return {"manifest.json": m, "launch.py": "print('hello')\n"}
apps = root + "/data/Apps/"
bundle(apps + "Viewer.app", app("org.example.viewer", "Example Viewer", "1.0.0", {"base": 1, "minpocket-sdk": 1},
       {"minpocket-sdk": "1.7.0-r2"}, "minpocket-sdk:none"))
bundle(apps + "Python.app", app("org.example.python", "Python Tool", "1.0.0", {"base": 1, "python3.12": 1},
       {"python3.12": "1.0.0"}, "python3.12:python3"))
bundle(apps + "Lua.app", app("org.example.lua", "Lua Tool", "1.0.0", {"base": 1, "lua5.4": 1}, {"lua5.4": "9.0.0"},
       "lua5.4:lua"))
bundle(apps + "Done.app", app("org.example.done", "Done", "2.0.0", {"base": 1}, None, "shell:sh"))
open(apps + "Broken.app", "w").write("not a zip")
bundle(root + "/private/Secret.app", app("org.example.secret", "Secret", "1.0.0", {"base": 1}))
def sdl(id, kind, requires):
    m = {"format": 1, "id": id, "name": "SDL " + kind, "version": "1.0.0", "target": "minpocket-aarch64-musl-v1",
         "kind": kind, "entry": {"path": "game", "interpreter": "sdl2:demo"}, "requires": requires,
         "integration": {"display": "sdl2-v1", "audio": "minpocket-v1"}}
    if kind == "service": m["integration"]["tray"] = True
    return {"manifest.json": m, "game": "#!/bin/sh\n"}
bundle(apps + "SDL.app", sdl("org.example.sdl", "ui", {"base": 1, "sdl2": 1}))
bad = root + "/bad/"
bundle(bad + "NoRuntime.app", sdl("org.example.sdlbare", "ui", {"base": 1}))
bundle(bad + "Service.app", sdl("org.example.sdlservice", "service", {"base": 1, "sdl2": 1}))
packs = root + "/data/System/RuntimePacks/"
bundle(packs + "sdl2.runtime", {"runtime.json": {"format": 1, "id": "sdl2", "abi": 1, "release": "2.32.10",
       "requires": {"base": 1}, "commands": {"demo": "bin/demo"}, "libraries": []}, "bin/demo": "#!/bin/sh\n"})
bundle(packs + "python.runtime", {"runtime.json": {"format": 1, "id": "python3.12", "abi": 1, "release": "1.1.0",
       "requires": {"base": 1}, "commands": {"python3": "bin/python3"}, "libraries": []}, "bin/python3": "#!/bin/sh\n"})
bundle(packs + "lua.runtime", {"runtime.json": {"format": 1, "id": "lua5.4", "abi": 1, "release": "5.4.0",
       "requires": {"base": 1}, "commands": {"lua": "bin/lua"}, "libraries": []}, "bin/lua": "#!/bin/sh\n"})
EOF
chmod -R a+rX "$fixture"; chmod 700 "$fixture/private"
"$H/bin/aarch64-buildroot-linux-musl-gcc" -O1 -g -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-format-truncation \
  -DMP_TMP_FIXTURE_STORE="\"$fixture\"" -I"$N" "$N/tests/app-install-review.c" \
  "$N/apps/platform/platform-common.c" "$N/apps/platform/platform-libs.c" "$N/cache-slot.c" \
  "$N/apps/platform/runtime-image-declaration.c" "$N/apps/platform/runtime-image-producer.c" \
  "$N/sdk/startup-cache.c" "$N/sdk/runtime-image.c" -o "$out/probe" -ljson-c
LD_LIBRARY_PATH="$S/usr/lib:$S/lib" "$S/lib/ld-musl-aarch64.so.1" --library-path "$S/usr/lib:$S/lib" "$out/probe"
rm -rf "$out"
