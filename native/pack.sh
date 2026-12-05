#!/bin/sh
set -eu
root=$(mktemp -d)
mkdir "$root/dev" "$root/proc" "$root/sys"
mknod "$root/dev/console" c 5 1
if [ "${MP1_REMOTE:-0}" = 1 ]; then
    set -- "$1" -DMINPOCKET_REMOTE=1 -I/minpocket-remote /minpocket-remote/storage.c
fi
font=$1
shift
cc -std=c11 -static -Os -Wall -Wextra -Werror -I"$font" "$@" $(pkg-config --cflags libdrm) \
    -DMINPOCKET_PROFILE_LINUX="${MP1_PROFILE_LINUX:-0}" \
    -DMINPOCKET_PROFILE_DRIVERS="${MP1_PROFILE_DRIVERS:-0}" \
    -DMINPOCKET_TEST_PIXEL_CLEAR="${MP1_TEST_PIXEL_CLEAR:-0}" \
    -DMINPOCKET_TEST_FIRST_FRAME="${MP1_TEST_FIRST_FRAME:-0}" \
    -DMINPOCKET_TEST_DIRECT_DRM="${MP1_TEST_DIRECT_DRM:-0}" \
    -DMINPOCKET_TEST_SHA256_CE="${MP1_TEST_SHA256_CE:-0}" \
    -DMINPOCKET_TEST_LINUX_SD_SPEED="${MP1_TEST_LINUX_SD_SPEED:-0}" \
    /minpocket-native/init.c /minpocket-native/display.c -o "$root/init" $(pkg-config --static --libs libdrm)
strip "$root/init"
find "$root" -exec touch -t 202611030000 {} +
(cd "$root" && find . -print0 | sort -z | cpio --quiet --reproducible --null -o -H newc --owner=0:0) > /tmp/native.cpio
gzip -n -9 </tmp/native.cpio >initramfs.cpio.gz
