#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
out=${1:-localdev/screen-foundation/checks}
mkdir -p "$out"
python3 scripts/minpocket-screen.py registry --check
python3 native/tests/screen-document.py
for example in fullscreen sidebar status-top; do
 symbol=$(printf '%s' "$example" | tr '-' '_')
 python3 scripts/minpocket-screen.py compile "framework/screens/examples/$example.json" --output "$out/$example.c" --symbol "example_$symbol"
done
python3 scripts/minpocket-screen.py compile native/tests/fixtures/screen.json --output "$out/fixture.c" --symbol fixture
${CC:-cc} -std=c11 ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -Inative \
 native/tests/screen.c native/screen/screen.c native/screen/components.generated.c \
 native/scene.c native/style.c native/ui.c native/font.c \
 "$out/fixture.c" "$out/fullscreen.c" "$out/sidebar.c" "$out/status-top.c" -o "$out/screen-test"
"$out/screen-test" "$out"
