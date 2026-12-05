"""ELF dependency closure inside an unpacked target root (shared by the platform and app packers)."""
import re
import subprocess
from pathlib import Path

INTERPRETER = 'lib/ld-musl-aarch64.so.1'  # the system C library/loader; never copied into packages


def closure(root, programs):
    """Return every root-relative path needed to run `programs` (interpreter, NEEDED libraries
    found in lib/ or usr/lib/, and symlink targets)."""
    root = Path(root)
    files = set()
    todo = list(programs)
    while todo:
        name = todo.pop()
        if name in files:
            continue
        path = root / name
        if not path.is_file():
            raise SystemExit('Missing application dependency: ' + name)
        if path.is_symlink():
            resolved = path.resolve()
            if not resolved.is_relative_to(root):
                raise SystemExit('Library alias escapes root: ' + name)
            todo.append(str(resolved.relative_to(root)))
        files.add(name)
        headers = subprocess.check_output(['readelf', '-l', '-d', path], text=True)
        interp = re.search(r'Requesting program interpreter: /([^\]]+)', headers)
        if interp:
            todo.append(interp.group(1))
        for library in re.findall(r'\(NEEDED\).*?\[([^\]]+)\]', headers):
            candidate = next((f'{d}/{library}' for d in ('lib', 'usr/lib') if (root / d / library).is_file()), None)
            if candidate is None:
                raise SystemExit('Missing library: ' + library)
            todo.append(candidate)
    return files
