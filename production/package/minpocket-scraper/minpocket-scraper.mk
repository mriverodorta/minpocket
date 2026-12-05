MINPOCKET_SCRAPER_VERSION = 0.1
MINPOCKET_SCRAPER_SITE = $(BR2_EXTERNAL_MINPOCKET_PATH)/../native
MINPOCKET_SCRAPER_SITE_METHOD = local
MINPOCKET_SCRAPER_DEPENDENCIES = minpocket-app-platform libcurl mbedtls json-c libpng jpeg ca-certificates
MINPOCKET_SCRAPER_LICENSE = GPL-2.0-only, CC0-1.0 (Monogram), MIT (Pixelarticons), BSD-2-Clause (LZ4), BSD-3-Clause (near-lossless preprocessing)
MINPOCKET_SCRAPER_LICENSE_FILES = vendor/pixelarticons/LICENSE vendor/lz4/LICENSE vendor/near-lossless/COPYING vendor/near-lossless/PATENTS

define MINPOCKET_SCRAPER_BUILD_CMDS
	rm -f $(@D)/screenscraper-build-auth.inc
	$(if $(MP_SCREENSCRAPER_AUTH_FILE),python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../scripts/screenscraper-auth.py generate "$(MP_SCREENSCRAPER_AUTH_FILE)" $(@D)/screenscraper-build-auth.inc,true)
	python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../design/compile-home.py --output $(@D)/home-layout-default.c
	python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../design/compile-theme.py --output $(@D)/theme-default.c
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -flto=auto -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) \
		$(@D)/scraper/app.c $(@D)/scraper/ui.c $(@D)/scraper/view.c \
		-L$(TARGET_DIR)/usr/lib -l:libminpocket-ui.so.1 -l:libminpocket.so.1 -lm -o $(@D)/scraper-app $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -fdata-sections -Wall -Wextra -Werror -I$(@D)/sdk/include $(@D)/session/tasks.c -L$(TARGET_DIR)/usr/lib -l:libminpocket.so.1 -o $(@D)/tasks-app $(TARGET_LDFLAGS) -Wl,--gc-sections
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -flto=auto -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) \
		$(if $(MP_SCREENSCRAPER_AUTH_FILE),-DMP_SCREENSCRAPER_APP_AUTH,) -pthread \
		$(@D)/scraper/worker.c $(@D)/scraper/options.c $(@D)/scraper/store.c $(@D)/scraper/http.c $(@D)/scraper/account.c $(@D)/scraper/image.c $(@D)/screenscraper-auth.c \
		$(@D)/asset-cache.c $(@D)/asset-codec.c $(@D)/asset-palette.c $(@D)/vendor/near-lossless/near-lossless.c $(@D)/vendor/lz4/lz4.c $(@D)/vendor/lz4/lz4hc.c \
		$(@D)/home-layout-default.c $(@D)/theme-default.c -o $(@D)/scraper-worker \
		$(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections -L$(TARGET_DIR)/usr/lib -l:libminpocket.so.1 -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -ljson-c -lpng16 -ljpeg -lz
	rm -f $(@D)/screenscraper-build-auth.inc
endef

define MINPOCKET_SCRAPER_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/scraper-app $(TARGET_DIR)/opt/minpocket-apps/scraper-app
	$(INSTALL) -D -m 0755 $(@D)/tasks-app $(TARGET_DIR)/opt/minpocket-apps/tasks-app
	$(INSTALL) -D -m 0755 $(@D)/scraper-worker $(TARGET_DIR)/opt/minpocket-apps/scraper-worker
endef

$(eval $(generic-package))
