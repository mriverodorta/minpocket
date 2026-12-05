MINPOCKET_APP_PLATFORM_VERSION = 0.1
MINPOCKET_APP_PLATFORM_SITE = $(BR2_EXTERNAL_MINPOCKET_PATH)/../native
MINPOCKET_APP_PLATFORM_SITE_METHOD = local
MINPOCKET_APP_PLATFORM_DEPENDENCIES = busybox json-c libarchive e2fsprogs mbedtls lua python3
MINPOCKET_APP_PLATFORM_LICENSE = GPL-2.0-only, Zlib (Clay), CC0-1.0 (Monogram), MIT (Pixelarticons), MIT/Unlicense (stb_truetype)

define MINPOCKET_APP_PLATFORM_BUILD_CMDS
	# appctl: package manager. libarchive and mbedcrypto load on demand (apps/platform/platform-libs.h).
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -flto=auto -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) \
		$(@D)/apps/platform/appctl.c $(@D)/apps/platform/platform-common.c $(@D)/apps/platform/platform-libs.c $(@D)/cache-slot.c $(@D)/apps/platform/runtime-image-declaration.c $(@D)/apps/platform/runtime-image-producer.c $(@D)/sdk/startup-cache.c $(@D)/sdk/runtime-image.c -o $(@D)/appctl $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections -ljson-c
	# minpocket-app-exec: app launcher (becomes the app); minpocket-applog: per-app log writer (libc only).
	$(TARGET_CC) $(TARGET_CFLAGS) -pthread -O2 -flto=auto -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) \
		$(@D)/apps/platform/app-exec.c $(@D)/apps/platform/app-worker.c $(@D)/apps/platform/platform-common.c $(@D)/apps/platform/platform-libs.c $(@D)/cache-slot.c $(@D)/apps/platform/runtime-image-declaration.c $(@D)/apps/platform/runtime-image-producer.c $(@D)/sdk/startup-cache.c $(@D)/sdk/runtime-image.c $(@D)/session/startup-boot.c $(@D)/session/startup-cache.c $(@D)/vendor/lz4/lz4.c -o $(@D)/minpocket-app-exec $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections -ljson-c
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -Wall -Wextra -Werror $(@D)/apps/platform/applog.c -o $(@D)/minpocket-applog $(TARGET_LDFLAGS)
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -fPIC -fvisibility=default -shared -Wall -Wextra -Werror -I$(@D)/sdk/include \
		$(@D)/sdk/client.c $(@D)/sdk/worker.c $(@D)/sdk/startup-cache.c $(@D)/sdk/runtime-image.c $(@D)/sdk/media.c $(@D)/sdk/media-decode.c $(@D)/sdk/transport.c $(@D)/sdk/theme.c $(@D)/font.c -Wl,-soname,libminpocket.so.1 \
		-Wl,--version-script=$(@D)/sdk/exports.map -o $(@D)/libminpocket.so.1 $(TARGET_LDFLAGS) -pthread -lm
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -fPIC -shared -Wall -Wextra -Werror -I$(@D)/sdk/include \
		-I$(STAGING_DIR)/usr/include $(@D)/sdk/bindings/lua/minpocket.c \
		-L$(@D) -l:libminpocket.so.1 -llua -o $(@D)/minpocket.so $(TARGET_LDFLAGS)
	$(MAKE) -C $(@D)/sdk CC="$(TARGET_CC)" CFLAGS="$(TARGET_CFLAGS) -O2" \
		LDFLAGS="$(TARGET_LDFLAGS)" OUT=$(@D)/ui-out ui
endef

define MINPOCKET_APP_PLATFORM_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/appctl $(TARGET_DIR)/opt/minpocket-apps/appctl
	$(INSTALL) -D -m 0755 $(@D)/minpocket-app-exec $(TARGET_DIR)/usr/libexec/minpocket-app-exec
	$(INSTALL) -D -m 0755 $(@D)/minpocket-applog $(TARGET_DIR)/usr/libexec/minpocket-applog
	$(INSTALL) -D -m 0644 $(@D)/apps/platform/app-policy $(TARGET_DIR)/usr/share/minpocket/app-policy
	$(INSTALL) -D -m 0644 $(BUSYBOX_DIR)/LICENSE $(TARGET_DIR)/opt/minpocket-apps/busybox.LICENSE
	# Shared OS libraries (one copy each in the /usr system image; production/pack-system-image.py).
	$(INSTALL) -D -m 0755 $(@D)/libminpocket.so.1 $(TARGET_DIR)/usr/lib/libminpocket.so.1
	$(INSTALL) -D -m 0755 $(@D)/ui-out/libminpocket-ui.so.1 $(TARGET_DIR)/usr/lib/libminpocket-ui.so.1
	$(INSTALL) -D -m 0644 $(@D)/sdk/bindings/python/minpocket.py $(TARGET_DIR)/opt/minpocket-sdk/python/minpocket.py
	$(INSTALL) -D -m 0755 $(@D)/minpocket.so $(TARGET_DIR)/opt/minpocket-sdk/lua/minpocket.so
endef

$(eval $(generic-package))
