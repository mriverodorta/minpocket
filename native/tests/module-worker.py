#!/usr/bin/env python3
"""Exercise the actual disposable root worker with synthetic installation history."""
import array
import copy
import errno
import fcntl
import hashlib
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys

store = Path(sys.argv[1]).resolve()
command = sys.argv[2:]
assert os.geteuid() == 0 and command
assert not store.exists(), "Use a new disposable fixture directory."
(store / "registry").mkdir(parents=True)
root = store / "installed/org.example.module/1.0.0"
(root / "modules").mkdir(parents=True)
source = root / "modules/menu.so"
source.write_bytes(b"abc")
module = {"path": "modules/menu.so", "bytes": 3, "sha256": hashlib.sha256(b"abc").hexdigest()}
record = {"id": "org.example.module", "version": "1.0.0", "root": str(root),
          "manifest": {"id": "org.example.module", "version": "1.0.0", "modules": {"menu-xmb": module}}}
history = store / "registry/history-app-org.example.module-1.0.0.json"
active = store / "registry/app-org.example.module.json"
def publish(value=record):
    history.write_text(json.dumps(value))
publish()
active.write_text(json.dumps(dict(record, version="9.0.0", root="/wrong/active/registry")))
checks = []

def request(label, expected, *, version="1.0.0", key="menu-xmb", malformed=False):
    parent, child = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    parent.settimeout(5)
    process = subprocess.Popen(command + ["export-module", record["id"], version, key, str(child.fileno())],
                               pass_fds=(child.fileno(),), stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    child.close()
    descriptors = []
    try:
        data, ancillary, flags, _ = parent.recvmsg(16, socket.CMSG_SPACE(4 * 4))
        for level, kind, payload in ancillary:
            assert level == socket.SOL_SOCKET and kind == socket.SCM_RIGHTS
            received = array.array("i"); received.frombytes(payload)
            descriptors.extend(received)
        stdout, stderr = process.communicate(timeout=5)
        assert not (flags & (socket.MSG_TRUNC | socket.MSG_CTRUNC))
        if malformed:
            assert process.returncode != 0 and not data and not descriptors, (label, stderr)
        else:
            assert process.returncode == 0, (label, stderr)
            assert len(data) == 16
            magic, version_tag, error, reserved = struct.unpack("=IIiI", data)
            assert (magic, version_tag, error, reserved) == (0x4D504D4A, 1, expected, 0), (label, data, stderr)
            assert len(descriptors) == (0 if expected else 1)
        if not expected and not malformed:
            fd = descriptors[0]
            assert fcntl.fcntl(fd, fcntl.F_GET_SEALS) == 15
            assert os.pread(fd, 3, 0) == b"abc"
            source.write_bytes(b"bad")
            assert os.pread(fd, 3, 0) == b"abc"
            try:
                os.pwrite(fd, b"x", 0)
                raise AssertionError("Returned module was writable.")
            except OSError as failure:
                assert failure.errno == errno.EPERM
            source.write_bytes(b"abc")
        checks.append(label)
    finally:
        for fd in descriptors: os.close(fd)
        parent.close()
        if process.poll() is None:
            process.kill(); process.communicate(timeout=5)

request("exact historical version survives active registry update", 0)
request("unknown module key", errno.ENOENT, key="unknown")
request("missing generation", errno.ENOENT, version="2.0.0")
request("invalid generation", errno.EINVAL, version="../1.0.0")
request("invalid key", errno.EINVAL, key="../menu")
bad = copy.deepcopy(record); bad["root"] = "/wrong/root"; publish(bad)
request("wrong historical root", errno.ESTALE)
bad = copy.deepcopy(record); bad["manifest"]["version"] = "2.0.0"; publish(bad)
request("mismatched manifest generation", errno.ESTALE)
publish(); source.write_bytes(b"bad")
request("corrupt exact opened bytes", errno.EBADMSG); source.write_bytes(b"abc")
source.unlink(); request("missing module", errno.ENOENT); source.write_bytes(b"abc")
source.unlink(); source.symlink_to("/etc/passwd")
request("module symlink", errno.ELOOP); source.unlink(); source.write_bytes(b"abc")
history.chmod(0o666); request("publicly writable authority rejected", errno.EACCES); history.chmod(0o644)
saved = store / "registry/other.json"; history.rename(saved); history.symlink_to("other.json")
request("history symlink rejected", errno.ELOOP); history.unlink(); saved.rename(history)
history.write_text('{"id":"first","id":"second"}')
request("malformed authority never returns bytes", None, malformed=True); publish()
bad = copy.deepcopy(record); bad["manifest"]["modules"] = []
publish(bad); request("malformed module schema", errno.EINVAL); publish()
plus_root = root.parent / "1.0.0+build.1"
(plus_root / "modules").mkdir(parents=True)
(plus_root / "modules/menu.so").write_bytes(b"abc")
plus = copy.deepcopy(record); plus["version"] = plus["manifest"]["version"] = "1.0.0+build.1"
plus["root"] = str(plus_root)
(store / "registry/history-app-org.example.module-1.0.0+build.1.json").write_text(json.dumps(plus))
request("valid build metadata in generation", 0, version="1.0.0+build.1")
print(json.dumps({"passed": len(checks), "checks": checks,
                  "device_changed": False, "sdk_session_integration": "pending"}, indent=2))
