MINPOCKET_LAUNCHER_VERSION = 0.1
MINPOCKET_LAUNCHER_SITE = $(BR2_EXTERNAL_MINPOCKET_PATH)/../native
MINPOCKET_LAUNCHER_SITE_METHOD = local
MINPOCKET_LAUNCHER_DEPENDENCIES = libdrm util-linux exfatprogs tinyalsa minpocket-ui2
MINPOCKET_LAUNCHER_LICENSE = GPL-2.0-only, CC0-1.0 (Monogram font), BSD-2-Clause (LZ4), BSD-3-Clause (near-lossless preprocessing), MIT (Pixelarticons), Zlib (Clay), OFL-1.1 (UI fonts), ISC/MIT/Apache-2.0 (smooth icon sources), MIT/Unlicense (stb_truetype)
MINPOCKET_LAUNCHER_LICENSE_FILES = vendor/lz4/LICENSE vendor/near-lossless/COPYING vendor/near-lossless/PATENTS vendor/pixelarticons/LICENSE vendor/clay/LICENSE.md fonts/smooth/inter-OFL.txt fonts/smooth/roboto-OFL.txt fonts/smooth/source-sans-3-OFL.txt fonts/smooth/noto-sans-OFL.txt fonts/smooth/be-vietnam-pro-OFL.txt icons/smooth/lucide-LICENSE icons/smooth/material-LICENSE icons/smooth/phosphor-LICENSE icons/smooth/tabler-LICENSE vendor/stb/stb_truetype.h

define MINPOCKET_LAUNCHER_BUILD_CMDS
	for theme in $(@D)/themes/*.json; do python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/compile-theme-package.py "$$theme" "$${theme%.json}.mpt"; python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/compile-theme-layout.py "$$theme" "$${theme%.json}.mpl"; done
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -Wall -Wextra -Werror -Wno-misleading-indentation $(@D)/dev-wifi-events.c -o $(@D)/minpocket-wifi-events $(TARGET_LDFLAGS)
	rm -f $(@D)/screenscraper-build-auth.inc
	$(if $(MP_SCREENSCRAPER_AUTH_FILE),python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../scripts/screenscraper-auth.py generate "$(MP_SCREENSCRAPER_AUTH_FILE)" $(@D)/screenscraper-build-auth.inc,true)
	python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../design/compile-navigation.py --output $(@D)/navigation-default.h
	python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../design/compile-artwork-fade.py --output $(@D)/artwork-fade.h
	python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../design/compile-home.py --output $(@D)/home-layout-default.c
	python3 $(BR2_EXTERNAL_MINPOCKET_PATH)/../design/compile-theme.py \
		--output $(@D)/theme-default.c
	$(TARGET_CC) $(TARGET_CFLAGS) -flto=auto -ffunction-sections -fdata-sections $(if $(MP_SCREENSCRAPER_AUTH_FILE),-DMP_SCREENSCRAPER_APP_AUTH,) -pthread -Wall -Wextra -Werror \
		-I$(@D) -I$(STAGING_DIR)/usr/include/libdrm \
		$(@D)/network-settings.c $(@D)/settings-network.c $(@D)/settings-appearance.c $(@D)/sdk/keyboard/keyboard.c $(@D)/sdk/ui/keyboard-input.c $(@D)/session/session.c $(@D)/session/checkpoint-store.c $(@D)/session/startup-cache.c $(@D)/sdk/startup-cache.c $(@D)/session/notifications.c $(@D)/apps/package.c $(@D)/apps/services.c $(@D)/controller-catalog.c $(@D)/controller-service.c $(@D)/sdk/keyboard/settings.c $(@D)/sdk/ui/controls.c $(@D)/sdk/ui/workspace.c $(@D)/sdk/ui/component-input.c $(@D)/sdk/ui/paint.c $(@D)/sdk/ui/action-dialog.c $(@D)/sdk/ui/charging-screen.c $(@D)/sdk/ui/task-switcher.c $(@D)/sdk/media.c $(@D)/sdk/ui/theme.c $(@D)/power-backdrop.c $(@D)/system-settings.c $(@D)/settings-view.c $(@D)/settings-catalog.c $(@D)/settings-sound.c $(@D)/launcher.c $(@D)/power-hold.c $(@D)/system-overlay.c $(@D)/shutdown-storage.c $(@D)/ui-performance.c $(@D)/graphics/service.c $(@D)/graphics/driver.c $(@D)/cache-slot.c $(@D)/game-prepare.c $(@D)/runtime-home.c $(@D)/screenscraper-auth.c $(@D)/vendor/lz4/lz4.c $(@D)/vendor/lz4/lz4hc.c $(@D)/asset-cache.c $(@D)/asset-codec.c $(@D)/vendor/near-lossless/near-lossless.c $(@D)/asset-platform.c $(@D)/home.c $(@D)/home-view.c $(@D)/home-preview.c $(@D)/scene.c $(@D)/game-art.c $(@D)/home-layout-default.c $(@D)/display.c $(@D)/dev.c $(@D)/battery.c $(@D)/font.c \
		$(@D)/sdk/theme.c $(@D)/sdk/ui/collection.c $(@D)/sdk/ui/form.c $(@D)/scene-runtime.c $(@D)/wifi.c $(@D)/wifi-linux.c $(@D)/ui.c $(@D)/style.c $(@D)/status-bar.c $(@D)/theme-default.c \
		$(@D)/indicators/battery.c $(@D)/indicators/wifi.c $(@D)/indicators/clock.c $(@D)/indicators/activity.c $(@D)/indicators/inspector.c \
		-o $(@D)/minpocket-launcher $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections -ldrm -lm -ldl
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -flto=auto -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-misleading-indentation -pthread -DMP_SETTINGS_TOOL -I$(@D) \
		$(@D)/system-settings.c -o $(@D)/minpocket-settings $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections
	$(TARGET_CC) $(TARGET_CFLAGS) -Wall -Wextra -Werror $(@D)/launcher-supervisor.c -o $(@D)/minpocket-init $(TARGET_LDFLAGS)
	$(TARGET_CC) $(TARGET_CFLAGS) -O2 -Wall -Wextra -Werror -I$(@D) $(@D)/services.c -o $(@D)/minpocket-services $(TARGET_LDFLAGS)
	$(TARGET_CC) $(TARGET_CFLAGS) -flto=auto -ffunction-sections -fdata-sections $(if $(MP_SCREENSCRAPER_AUTH_FILE),-DMP_SCREENSCRAPER_APP_AUTH,) -pthread -Wall -Wextra -Werror -Wno-misleading-indentation -DMP_LIBRARY_TOOL -DMP_HOME_THEME_CACHE -I$(@D) \
		$(@D)/runtime-home.c $(@D)/session/checkpoint-store.c $(@D)/library-sd2.c $(@D)/screenscraper-auth.c $(@D)/vendor/lz4/lz4.c $(@D)/vendor/lz4/lz4hc.c $(@D)/asset-platform.c $(@D)/asset-cache.c $(@D)/asset-codec.c $(@D)/vendor/near-lossless/near-lossless.c \
		$(@D)/home-view.c $(@D)/home.c $(@D)/home-layout-default.c $(@D)/game-art.c \
		$(@D)/sdk/theme.c $(@D)/sdk/ui/collection.c $(@D)/scene-runtime.c $(@D)/sdk/ui/controls.c $(@D)/sdk/ui/form.c $(@D)/scene.c $(@D)/font.c $(@D)/ui.c $(@D)/style.c $(@D)/theme-default.c \
		-o $(@D)/minpocket-library $(TARGET_LDFLAGS) -pthread -lm -flto=auto -Wl,--gc-sections
	$(TARGET_CC) $(TARGET_CFLAGS) -flto=auto -ffunction-sections -fdata-sections -Wall -Wextra -Werror -Wno-misleading-indentation \
		$(@D)/data.c -o $(@D)/minpocket-data $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections -lfdisk
	$(TARGET_CC) $(TARGET_CFLAGS) -flto=auto -ffunction-sections -fdata-sections -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) $(@D)/session/platform-command.c $(@D)/system-image.c -o $(@D)/minpocket-appctl $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections
	$(TARGET_CC) $(TARGET_CFLAGS) -flto=auto -ffunction-sections -fdata-sections -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) $(@D)/session/ctl.c -o $(@D)/minpocket-sessionctl $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections
	$(TARGET_CC) $(TARGET_CFLAGS) -flto=auto -ffunction-sections -fdata-sections -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) $(@D)/session/watchdog.c -o $(@D)/minpocket-watchdog $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections
	$(TARGET_CC) $(TARGET_CFLAGS) -flto=auto -ffunction-sections -fdata-sections -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -I$(@D) -I$(TINYALSA_DIR)/include $(@D)/session/audio.c -o $(@D)/minpocket-audio $(TARGET_LDFLAGS) -flto=auto -Wl,--gc-sections -ltinyalsa
	rm -f $(@D)/screenscraper-build-auth.inc
endef

define MINPOCKET_LAUNCHER_INSTALL_TARGET_CMDS
	mkdir -p $(TARGET_DIR)/usr/share/minpocket-themes
	cp $(@D)/themes/*.mpt $(@D)/themes/*.mpl $(@D)/themes/*.json $(TARGET_DIR)/usr/share/minpocket-themes/
	$(INSTALL) -m 0644 $(@D)/sdk/COPYING $(TARGET_DIR)/usr/share/minpocket-themes/COPYING
	mkdir -p $(TARGET_DIR)/usr/share/minpocket/fonts $(TARGET_DIR)/usr/share/minpocket/icons $(TARGET_DIR)/usr/share/minpocket/licenses
	cp $(@D)/fonts/smooth/*.ttf $(TARGET_DIR)/usr/share/minpocket/fonts/
	cp $(@D)/fonts/smooth/*-OFL.txt $(@D)/icons/smooth/*-LICENSE $(TARGET_DIR)/usr/share/minpocket/licenses/
	cp $(@D)/icons/smooth/*.mpi $(TARGET_DIR)/usr/share/minpocket/icons/
	chmod 0644 $(TARGET_DIR)/usr/share/minpocket/fonts/* $(TARGET_DIR)/usr/share/minpocket/icons/* $(TARGET_DIR)/usr/share/minpocket/licenses/*

	$(INSTALL) -D -m 0755 $(@D)/minpocket-wifi-events $(TARGET_DIR)/sbin/minpocket-wifi-events
	$(INSTALL) -D -m 0644 $(TINYALSA_DIR)/NOTICE $(TARGET_DIR)/usr/share/licenses/tinyalsa/NOTICE
	$(foreach service,appctl sessionctl watchdog audio settings services,$(INSTALL) -D -m 0755 $(@D)/minpocket-$(service) $(TARGET_DIR)/sbin/minpocket-$(service);)
	$(INSTALL) -D -m 0755 $(@D)/minpocket-launcher $(TARGET_DIR)/sbin/minpocket-launcher
	$(INSTALL) -D -m 0755 $(@D)/minpocket-init $(TARGET_DIR)/sbin/minpocket-init
	$(INSTALL) -D -m 0755 $(@D)/minpocket-library $(TARGET_DIR)/sbin/minpocket-library
	$(INSTALL) -D -m 0755 $(@D)/minpocket-data $(TARGET_DIR)/sbin/minpocket-data
	$(INSTALL) -D -m 0644 $(@D)/vendor/near-lossless/COPYING $(TARGET_DIR)/usr/share/licenses/minpocket-near-lossless/COPYING
	$(INSTALL) -D -m 0644 $(@D)/vendor/near-lossless/PATENTS $(TARGET_DIR)/usr/share/licenses/minpocket-near-lossless/PATENTS
	$(INSTALL) -D -m 0644 $(@D)/vendor/pixelarticons/LICENSE $(TARGET_DIR)/usr/share/licenses/pixelarticons/LICENSE
	$(INSTALL) -D -m 0644 $(@D)/vendor/clay/LICENSE.md $(TARGET_DIR)/usr/share/licenses/clay/LICENSE.md
	ln -sf sbin/minpocket-init $(TARGET_DIR)/init
	rm -f $(TARGET_DIR)/etc/localtime $(TARGET_DIR)/etc/timezone
endef

$(eval $(generic-package))
