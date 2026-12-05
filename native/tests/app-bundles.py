#!/usr/bin/env python3
"""Exercise the actual target ZIP/manifest validator inside its build root."""
import copy
import hashlib
import json
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import zipfile

root = Path(sys.argv[1]).resolve()
# Optional explicit loader command for read-only cross-build sysroots. The
# ordinary image qualification still uses the original chroot command.
validator = sys.argv[2:]
base = {"format": 1, "id": "org.example.organizer", "name": "Organizer",
        "version": "1.0.0", "target": "minpocket-aarch64-musl-v1", "kind": "cli",
        "entry": {"path": "launch.sh", "interpreter": "shell:sh"},
        "requires": {"base": 1, "shell": 1}, "background": False}
checks = []
with tempfile.TemporaryDirectory(prefix="bundle-tests-", dir=root / "tmp") as temporary:
    directory = Path(temporary)
    def check(label, expected, manifest=None, extra=(), entry_body=b"#!/bin/sh\necho hello\n"):
        archive = directory / (str(len(checks)) + ".app")
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as output:
            output.writestr("manifest.json", manifest if isinstance(manifest, str) else json.dumps(manifest or base))
            if entry_body is not None:
                output.writestr("launch.sh", entry_body)
            for name, body, mode in extra:
                item = zipfile.ZipInfo(name)
                item.create_system = 3
                item.external_attr = mode << 16
                output.writestr(item, body)
        device_path = "/" + str(archive.relative_to(root))
        command = (validator + ["validate", "app", str(archive)] if validator else
                   ["chroot", str(root), "/opt/minpocket-apps/appctl", "validate", "app", device_path])
        result = subprocess.run(command,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        assert (result.returncode == 0) == expected, (label, result.stdout, result.stderr)
        checks.append({"case": label, "accepted": result.returncode == 0})

    check("ordinary shell app", True)
    check("safe internal symlink", True, entry_body=None,
          extra=[("launch.sh", b"scripts/main.sh", stat.S_IFLNK | 0o777),
                 ("scripts/main.sh", b"echo hello\n", stat.S_IFREG | 0o644)])
    check("parent traversal", False, extra=[("../outside", b"x", stat.S_IFREG | 0o644)])
    check("absolute path", False, extra=[("/tmp/outside", b"x", stat.S_IFREG | 0o644)])
    check("escaping symlink", False, extra=[("assets/link", b"../../outside", stat.S_IFLNK | 0o777)])
    check("writing through symlink", False,
          extra=[("assets/alias", b"../scripts", stat.S_IFLNK | 0o777),
                 ("assets/alias/file", b"x", stat.S_IFREG | 0o644)])
    check("duplicate archive path", False, extra=[("launch.sh", b"echo changed", stat.S_IFREG | 0o644)])
    check("device file", False, extra=[("device", b"", stat.S_IFCHR | 0o600)])
    check("duplicate JSON key", False, manifest=json.dumps(base)[:-1] + ',"kind":"service"}')
    check("unknown manifest field", False, manifest=dict(base, autostart=True))
    module = {"path": "modules/menu.so", "bytes": 3, "sha256": hashlib.sha256(b"abc").hexdigest()}
    check("declared optional module", True, manifest=dict(base, modules={"menu-xmb": module}),
          extra=[("modules/menu.so", b"abc", stat.S_IFREG | 0o644)])
    check("corrupt optional module", False, manifest=dict(base, modules={"menu-xmb": module}),
          extra=[("modules/menu.so", b"bad", stat.S_IFREG | 0o644)])
    check("missing optional module", False, manifest=dict(base, modules={"menu-xmb": module}))
    check("wrong optional module size", False, manifest=dict(base, modules={"menu-xmb": dict(module, bytes=2)}),
          extra=[("modules/menu.so", b"abc", stat.S_IFREG | 0o644)])
    check("optional module symlink", False, manifest=dict(base, modules={"menu-xmb": module}),
          extra=[("modules/menu.so", b"actual.so", stat.S_IFLNK | 0o777),
                 ("modules/actual.so", b"abc", stat.S_IFREG | 0o644)])
    check("optional module escapes bundle", False,
          manifest=dict(base, modules={"menu-xmb": dict(module, path="../outside")}))
    check("optional module unknown field", False,
          manifest=dict(base, modules={"menu-xmb": dict(module, preload=True)}))
    check("optional module duplicate JSON key", False,
          manifest=json.dumps(dict(base, modules={"menu-xmb": module}))[:-1] + ',"modules":{}}')
    check("optional modules wrong type", False, manifest=dict(base, modules=[]))
    check("minimum runtime release", True, manifest=dict(base, runtime_minimums={"shell": "1.37.0-r1"}))
    check("minimum for undeclared runtime", False, manifest=dict(base, runtime_minimums={"minpocket-ui": "1.1.0-r1"}))
    check("invalid runtime minimum", False, manifest=dict(base, runtime_minimums={"shell": 1}))
    check("minimum for base ABI", False, manifest=dict(base, runtime_minimums={"base": "1"}))
    check("unsupported architecture", False, manifest=dict(base, target="x86_64-linux-gnu"))
    check("hidden application identity", False, manifest=dict(base, id=".hidden"))
    check("invalid version", False, manifest=dict(base, version="next"))
    check("headless tray integration", True, manifest=dict(base, integration={"tray": True}))
    check("missing required name", False, manifest={k: v for k, v in base.items() if k != "name"})
    check("service without background", False, manifest=dict(base, kind="service"))
    check("embedded NUL argument", False, manifest=dict(base, entry=dict(base["entry"], args=["a\0b"])))
    check("missing entry", False, entry_body=None)
    check("standard shell shebang", True, manifest=dict(base, entry={"path": "launch.sh"}))
    check("native entry requires ELF", False, manifest=dict(base, entry={"path": "launch.sh"}), entry_body=b"echo no-interpreter\n")
    check("GUI requires display integration", False, manifest=dict(base, kind="ui"))
    gui=dict(base, kind="ui", requires=dict(base["requires"], **{"minpocket-sdk":1}), integration={"display":"minpocket-v1","audio":"minpocket-v1","tray":True,"events":True})
    check("graphical shell adapter", True, manifest=gui)
    check("graphical emulator adapter", True, manifest=dict(gui,kind="emulator"))
    graphical_service = dict(gui, kind="service", background=True)
    check("service with on-demand display", True, manifest=graphical_service)
    check("service display requires tray activity", False,
          manifest=dict(graphical_service, integration={"display":"minpocket-v1"}))
    check("scheduled GUI requires background", False, manifest=dict(gui,integration=dict(gui["integration"],schedule=True)))
    check("scheduled background GUI", True, manifest=dict(gui,background=True,integration=dict(gui["integration"],schedule=True,watch=True)))
    check("GUI requires shared SDK", False, manifest=dict(gui,requires=base["requires"]))
    check("SDL backend not implemented", False, manifest=dict(gui,integration={"display":"sdl2-v1"}))
    check("CLI cannot acquire display", False, manifest=dict(gui,kind="cli"))
    check("wrong integration boolean type", False, manifest=dict(gui,integration={"display":"minpocket-v1","tray":"true"}))
    check("unknown audio backend", False, manifest=dict(gui,integration={"display":"minpocket-v1","audio":"alsa"}))
    check("legacy library-read capability", True, manifest=dict(gui,integration=dict(gui["integration"],library_read=True)))
    check("background audio capability", True, manifest=dict(gui,background=True,integration=dict(gui["integration"],background_audio=True)))
    check("background audio needs background", False, manifest=dict(gui,integration=dict(gui["integration"],background_audio=True)))
    check("background audio needs audio integration", False, manifest=dict(gui,background=True,integration={"display":"minpocket-v1","background_audio":True}))
    check("restart requires background", False, manifest=dict(gui,restart="on-failure"))
    check("restart on failure", True, manifest=dict(gui,background=True,restart="on-failure"))
    check("unknown restart policy", False, manifest=dict(gui,background=True,restart="always"))
    scheduled=dict(gui,background=True,integration=dict(gui["integration"],schedule=True))
    check("interval and daily activation", True, manifest=dict(scheduled,activation={"interval_seconds":60,"daily":"04:30"}))
    check("invalid interval", False, manifest=dict(scheduled,activation={"interval_seconds":1}))
    check("invalid daily activation", False, manifest=dict(scheduled,activation={"daily":"25:10"}))
    check("activation needs schedule permission", False, manifest=dict(gui,background=True,activation={"interval_seconds":60}))
    check("event activation", True, manifest=dict(gui,background=True,activation={"on_event":"system.wifi.connected"}))
    check("event activation needs events permission", False, manifest=dict(gui,background=True,integration={"display":"minpocket-v1"},activation={"on_event":"system.wifi.connected"}))
    check("separate catalog artwork paths", True,
          manifest=dict(gui, icon="assets/icon.mps", banner="assets/banner.mps"),
          extra=[("assets/icon.mps", b"icon", stat.S_IFREG | 0o644),
                 ("assets/banner.mps", b"banner", stat.S_IFREG | 0o644)])
    check("missing banner", False, manifest=dict(gui, banner="assets/banner.mps"))
    check("banner path may not escape bundle", False, manifest=dict(gui, banner="../banner.mps"))
    check("default icon color", True, manifest=dict(gui,color="#414868"))
    check("invalid icon color", False, manifest=dict(gui,color="#gggggg"))
    check("untrusted scraper identity rejected", False, manifest=dict(gui,id="scraper"))

    for path in (root / "tmp").glob("minpocket-validate-*"):
        raise AssertionError("Validator left staging files: " + str(path))

print(json.dumps({"checks": checks, "passed": len(checks)}, indent=2))
