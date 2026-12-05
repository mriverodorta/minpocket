#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
case $(uname -s) in Linux) ;; *) echo 'Session checks require Linux.' >&2; exit 2;; esac
out=${1:-build/tests/session}
mkdir -p "$out"
out=$(cd "$out" && pwd)
compiler=${CC:-cc}
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror native/tests/crc32.c -o "$out/crc32"
"$out/crc32"
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror native/tests/input-snapshot.c -o "$out/input-snapshot"
"$out/input-snapshot"
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror \
 "-DMP_INPUT_TEST_ROOT=\"$out/input-fixture-$$\"" native/tests/input-device.c -o "$out/input-device"
"$out/input-device"
sdk="$out/sdk"
mkdir -p "$sdk"
sdk=$(cd "$sdk" && pwd)
make -s -C native/sdk CC="$compiler" CFLAGS="${CFLAGS:--O1 -g} -fsanitize=address,undefined" OUT="$sdk" "$sdk/libminpocket.so.1" "$sdk/libminpocket-ui.so.1"
export LD_LIBRARY_PATH="$sdk${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
policy_binary="$out/policy"
"$compiler" ${CFLAGS:--O1 -g} "-DMP_CHECKPOINT_DIRECTORY=\"$policy_binary-checkpoint\"" -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,--wrap=open -Inative \
 native/tests/session.c native/session/startup-boot.c native/session/startup-cache.c native/sdk/startup-cache.c native/vendor/lz4/lz4.c native/session/checkpoint-store.c native/game-prepare.c native/sdk/keyboard/keyboard.c native/sdk/keyboard/settings.c native/sdk/ui/*.c native/sdk/theme.c native/system-settings.c native/session/notifications.c native/apps/package.c native/apps/services.c native/status-bar.c native/style.c native/scene.c native/indicators/activity.c native/font.c native/ui.c native/theme-default.c -lm -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$policy_binary"
"$policy_binary"
if [ "$(id -u)" -eq 0 ]; then
 "$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Inative native/tests/image-recovery-session.c -o "$out/image-recovery-session"
 "$out/image-recovery-session"
 "$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -ffunction-sections -fdata-sections -Wl,--gc-sections -Inative native/tests/module-session.c native/session/notifications.c native/apps/services.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/module-session"
 "$out/module-session"
else
 echo 'Module root-worker descriptor checks require a separate root Linux run.'
fi

"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -Inative \
 native/tests/system-settings.c native/system-settings.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/settings"
"$out/settings"
"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -Inative \
 native/tests/appearance.c native/settings-appearance.c native/settings-sound.c native/system-settings.c native/indicators/clock.c \
 native/indicators/battery.c native/battery.c native/theme-default.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/appearance"
"$out/appearance"
"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -Inative \
 native/tests/home-preview.c native/home-preview.c -L"$sdk" -lminpocket -lm -o "$out/home-preview"
"$out/home-preview"

"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Inative \
 native/tests/notifications.c native/session/notifications.c native/font.c native/ui.c native/theme-default.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/notifications"
"$out/notifications"
"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Inative \
 native/tests/activity.c native/indicators/activity.c native/status-bar.c native/font.c \
 native/ui.c native/style.c native/theme-default.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/activity"
"$out/activity"

cp native/apps/platform/app-policy "$out/app-policy"
"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -Inative \
 -DMP_APP_POLICY="\"$out/app-policy\"" native/tests/app-platform.c native/apps/package.c native/apps/services.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/platform"
"$out/platform"
"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Inative \
 native/tests/app-client.c native/sdk/client.c native/sdk/transport.c native/font.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/client"
"$out/client"
"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Inative \
 native/tests/sdk-client.c native/sdk/client.c native/sdk/transport.c native/font.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/sdk-client"
"$out/sdk-client"

"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Inative \
 native/tests/audio-pcm.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/audio-pcm"
"$out/audio-pcm"
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Inative \
 native/tests/audio-path.c -o "$out/audio-path"
"$out/audio-path"

"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -Inative \
 native/tests/notification-playback.c -L"$sdk" -lminpocket-ui -lminpocket -lm -o "$out/notification-playback"
"$out/notification-playback"

"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation native/tests/checkpoint-store.c native/session/checkpoint-store.c -o "$out/checkpoint-store"
"$out/checkpoint-store"
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -Wall -Wextra -Werror -Inative/sdk/include native/sdk/tests/checkpoint.c -o "$out/checkpoint-api"
"$out/checkpoint-api"
