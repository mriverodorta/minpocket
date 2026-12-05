#!/bin/sh
# Install the runtime themes, UI fonts and icon packs on a disposable root test
# host (for example the CI container), the same way the minpocket-launcher
# package installs them. Then run: MP_CHECK_SYSTEM_ASSETS=1 make check
# Never run this on a workstation or a device.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
[ "$(id -u)" = 0 ] || { echo 'Run as root on a disposable test host.' >&2; exit 2; }
themes=/usr/share/minpocket-themes
share=/usr/share/minpocket
mkdir -p "$themes" "$share/fonts" "$share/icons" "$share/licenses"
for theme in "$root"/native/themes/*.json; do
 name=$(basename "$theme" .json)
 python3 "$root/production/compile-theme-package.py" "$theme" "$themes/$name.mpt"
 python3 "$root/production/compile-theme-layout.py" "$theme" "$themes/$name.mpl"
 cp "$theme" "$themes/"
done
cp "$root"/native/fonts/smooth/*.ttf "$share/fonts/"
cp "$root"/native/fonts/smooth/*-OFL.txt "$root"/native/icons/smooth/*-LICENSE "$share/licenses/"
cp "$root"/native/icons/smooth/*.mpi "$share/icons/"
chmod 0644 "$themes"/* "$share"/fonts/* "$share"/icons/* "$share"/licenses/*
echo "Installed test assets under $themes and $share"
