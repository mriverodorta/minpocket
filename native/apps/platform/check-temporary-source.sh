#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../../.." && pwd)
cd "$root"
case $(uname -s) in Linux) ;; *) echo 'Temporary source checks require Linux.' >&2; exit 2;; esac
out=${1:-build/tests/temporary-source}
mkdir -p "$out"
compiler=${CC:-cc}
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation native/tests/temporary-source.c -o "$out/probe"
"$out/probe"
