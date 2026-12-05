#!/usr/bin/env python3
"""Validate private ScreenScraper settings or generate build-only app credentials.

No network access. No shell evaluation. No credential values in diagnostics.
The generated data only obscures casual inspection; it is not encryption.
"""
import argparse
import os
from pathlib import Path
import hashlib
import stat
import sys
import tempfile

LIMIT = 255
FIELDS = {"user", "pass", "devid", "devpassword", "devdebugpassword"}


class AuthError(Exception):
    pass


def read_settings(path):
    fd = os.open(path, os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0) |
                 getattr(os, "O_NONBLOCK", 0))
    with os.fdopen(fd, "rb") as stream:
        info = os.fstat(stream.fileno())
        if not stat.S_ISREG(info.st_mode) or info.st_mode & 0o077:
            raise AuthError("Credential file must be regular with mode 0600 or 0400.")
        data = stream.read(16385)
    if len(data) > 16384:
        raise AuthError("Credential file exceeds the size limit.")
    values = {}
    for number, raw in enumerate(data.decode("utf-8").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        split = min((line.find(c) for c in ":=" if c in line), default=-1)
        if split < 1:
            raise AuthError(f"Invalid credential field on line {number}.")
        key, value = line[:split].strip(), line[split + 1:].strip()
        if key == "debugpassword":
            key = "devdebugpassword"  # Compatibility with the original private field.
        if key not in FIELDS or key in values:
            raise AuthError(f"Unknown or duplicate credential field on line {number}.")
        if value[:1] in ("\"", "'"):
            if len(value) < 2 or value[-1] != value[0]:
                raise AuthError(f"Unclosed value on line {number}.")
            value = value[1:-1]
        if any(ord(c) < 32 or ord(c) == 127 for c in value):
            raise AuthError(f"Invalid control character on line {number}.")
        if len(value.encode("utf-8")) > LIMIT:
            raise AuthError(f"Credential field exceeds the size limit on line {number}.")
        values[key] = value
    return values


def generate(values, output):
    if not values.get("devid") or not values.get("devpassword"):
        raise AuthError("Developer credentials are incomplete; no build credentials were generated.")
    if output.name != "screenscraper-build-auth.inc":
        raise AuthError("Generated credentials require the reserved build-only filename.")
    parts = ["/* MINPOCKET PRIVATE APPLICATION AUTH: never publish this generated file. */\n"]
    # Never encode user/pass or devdebugpassword. Only application credentials ship.
    for key, symbol in (("devid", "id"), ("devpassword", "password")):
        data = values[key].encode("utf-8") + b"\0"
        # Deterministic pad: the same credentials give the same binary, so a rebuilt Scraper.app keeps
        # its system release identity. The pad ships next to the data, so randomness added no secrecy.
        pad = hashlib.shake_256(b"minpocket-screenscraper-pad:" + key.encode() + b":" + data).digest(len(data))
        encoded = bytes(a ^ b for a, b in zip(data, pad))
        for suffix, chunk in (("pad", pad), ("data", encoded)):
            body = ",".join(str(n) for n in chunk)
            parts.append(f"static const volatile unsigned char mp_ss_{symbol}_{suffix}[] = {{{body}}};\n")
    output.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix=".screenscraper-auth-", dir=output.parent)
    try:
        with os.fdopen(fd, "w") as stream:
            stream.write("".join(parts))
        os.replace(name, output)
    finally:
        if os.path.exists(name):
            os.unlink(name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("check", "generate"))
    parser.add_argument("file", type=Path)
    parser.add_argument("output", type=Path, nargs="?")
    args = parser.parse_args()
    try:
        values = read_settings(args.file)
        if args.action == "check":
            if args.output:
                raise AuthError("Check does not accept an output path.")
            account = bool(values.get("user") and values.get("pass"))
            developer = bool(values.get("devid") and values.get("devpassword"))
            print("Account credentials: " + ("ready" if account else "incomplete"))
            print("Developer credentials: " + ("ready" if developer else "incomplete"))
            print("Separate debug credential: " + ("present; private only" if values.get("devdebugpassword") else "absent"))
            return 0 if developer else 2
        if not args.output or args.file.resolve() == args.output.resolve():
            raise AuthError("Generate requires a separate build-only output path.")
        generate(values, args.output)
        print("Application build credentials generated. Personal and debug credentials excluded.")
        return 0
    except AuthError as error:
        print(str(error), file=sys.stderr)
    except (OSError, UnicodeError):
        print("Cannot read private credentials or write build credentials.", file=sys.stderr)
    return 1


if __name__ == "__main__":
    sys.exit(main())
