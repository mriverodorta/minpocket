# SPDX-License-Identifier: GPL-2.0-only
# Use the matching Linux/AArch64 musl compiler for device artifacts.
CC ?= cc
CFLAGS ?= -O2
OUT ?= build
SDK := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
NATIVE := $(SDK)/..
FONT_HEADERS := $(SDK)/include/minpocket-theme.h $(NATIVE)/font.h $(NATIVE)/font-smooth.inc $(NATIVE)/style-resources.inc $(NATIVE)/font-resource-check.inc $(SDK)/include/minpocket-font.h $(SDK)/include/minpocket-style.h $(NATIVE)/icons/identities.generated.h $(NATIVE)/vendor/stb/stb_truetype.h $(NATIVE)/pixelarticons-font.generated.h $(NATIVE)/button-prompts-extended.h $(NATIVE)/apps/file-manager/icons.h
KEYBOARD_SOURCE := $(SDK)/keyboard/keyboard.c $(SDK)/keyboard/settings.c
UI_SOURCES := $(wildcard $(SDK)/ui/*.c) $(KEYBOARD_SOURCE) $(SDK)/keyboard/session.c $(NATIVE)/ui.c $(NATIVE)/scene.c
KEYBOARD_HEADERS := $(SDK)/include/minpocket-keyboard-settings.h $(SDK)/include/minpocket-controls.h $(SDK)/include/minpocket-layout.h $(SDK)/include/minpocket-ui.h
KEYBOARD_HEADERS += $(SDK)/include/minpocket-keyboard.h $(NATIVE)/font.h $(NATIVE)/font-smooth.inc $(NATIVE)/style-resources.inc $(NATIVE)/font-resource-check.inc $(NATIVE)/sdk/include/minpocket-style.h $(NATIVE)/icons/identities.generated.h $(NATIVE)/vendor/stb/stb_truetype.h $(NATIVE)/pixel.h $(NATIVE)/pixel-span.h \
	$(NATIVE)/button-prompts.h $(NATIVE)/button-prompts-extended.h $(NATIVE)/pixelarticons-font.generated.h
UI_HEADERS := $(NATIVE)/graphics/protocol.h $(SDK)/ui/document-private.h $(SDK)/include/minpocket-scene.h $(SDK)/ui/scene-internal.h $(SDK)/ui/scene-format.h $(SDK)/ui/scene-fade.h $(SDK)/include/minpocket-document.h $(SDK)/include/minpocket-theme.h $(SDK)/include/minpocket-clay.h $(SDK)/include/minpocket-appearance.h $(SDK)/include/minpocket-controllers.h $(SDK)/Makefile $(SDK)/include/minpocket-controls.h
UI_HEADERS += $(SDK)/include/minpocket-gallery.h $(SDK)/include/minpocket-components.h $(SDK)/include/minpocket-layout.h $(SDK)/include/minpocket-motion.h $(NATIVE)/vendor/clay/clay.h
UI_HEADERS += $(SDK)/include/minpocket-ui.h $(SDK)/include/minpocket-picker.h $(SDK)/include/minpocket.h $(SDK)/ui/internal.h $(SDK)/ui/directory.h $(SDK)/ui/action-dialog.h $(SDK)/ui/task-switcher.h $(SDK)/ui/charging-screen.h \
	$(NATIVE)/font.h $(NATIVE)/box-blur.h $(NATIVE)/text-wrap.h $(NATIVE)/pixel.h $(NATIVE)/pixel-span.h $(NATIVE)/library-paths.h
.PHONY: all lua ui check-abi check-media check-ui check-components check-keyboard check-keyboard-shared check-keyboard-session clean
all: $(OUT)/libminpocket.so.1 $(OUT)/libminpocket-ui.so.1 $(OUT)/hello $(OUT)/ui-example $(OUT)/task-switcher-example $(OUT)/workspace-example $(OUT)/theme-example $(OUT)/scene-example $(OUT)/startup-example $(OUT)/runtime-image-example $(OUT)/install-request-example $(OUT)/media-example $(OUT)/video-example $(OUT)/gallery-example
$(OUT):
	mkdir -p $@
$(OUT)/libminpocket.so.1: $(SDK)/client.c $(SDK)/worker.c $(SDK)/include/minpocket-worker.h $(SDK)/startup-cache.c $(SDK)/runtime-image.c $(SDK)/media.c $(SDK)/media-decode.c $(SDK)/include/minpocket-media.h $(SDK)/include/minpocket-runtime-image.h $(SDK)/include/minpocket-startup-cache.h $(SDK)/modal.h $(SDK)/transport.c $(SDK)/theme.c $(SDK)/theme-file.h $(NATIVE)/font.c $(SDK)/include/minpocket.h $(SDK)/transport.h $(NATIVE)/session/protocol.h $(SDK)/exports.map $(FONT_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -fPIC -shared -Wall -Wextra -Werror -I$(SDK)/include \
		$(SDK)/client.c $(SDK)/worker.c $(SDK)/startup-cache.c $(SDK)/runtime-image.c $(SDK)/media.c $(SDK)/media-decode.c $(SDK)/transport.c $(SDK)/theme.c $(NATIVE)/font.c \
		-Wl,-soname,libminpocket.so.1 -Wl,--version-script=$(SDK)/exports.map -o $@ -pthread -lm $(LDFLAGS)
	ln -sf libminpocket.so.1 $(OUT)/libminpocket.so
ui: $(OUT)/libminpocket-ui.so.1
$(OUT)/libminpocket-ui.so.1: $(UI_SOURCES) $(UI_HEADERS) $(KEYBOARD_HEADERS) $(SDK)/keyboard/internal.h $(SDK)/modal.h $(SDK)/ui/exports.map $(OUT)/libminpocket.so.1 | $(OUT)
	$(CC) $(CFLAGS) -fPIC -shared -Wall -Wextra -Werror -Wno-misleading-indentation -pthread $(UI_SOURCES) \
		-L$(OUT) -lminpocket \
		-Wl,-Bsymbolic-functions -Wl,-soname,libminpocket-ui.so.1 -Wl,--version-script=$(SDK)/ui/exports.map -o $@ $(LDFLAGS) -lm
	ln -sf libminpocket-ui.so.1 $(OUT)/libminpocket-ui.so
$(OUT)/ui-example: $(SDK)/examples/ui.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -o $@ $(LDFLAGS) -lm
$(OUT)/task-switcher-example: $(SDK)/examples/task-switcher.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -o $@ $(LDFLAGS) -lm
$(OUT)/task-manager-example: $(SDK)/examples/task-manager.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -o $@ $(LDFLAGS) -lm
$(OUT)/worker-job-example: $(SDK)/examples/worker-job.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -o $@ $(LDFLAGS)
$(OUT)/test-worker-job: $(SDK)/tests/worker-job.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include -I$(NATIVE) $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $@
check-worker-job: $(OUT)/test-worker-job
	$(OUT)/test-worker-job
$(OUT)/test-ui: $(SDK)/tests/ui.c $(OUT)/libminpocket-ui.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui \
		-Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $@
check-ui: $(OUT)/test-ui
	$(OUT)/test-ui
check-keyboard: $(OUT)/test-keyboard
	$(OUT)/test-keyboard
# T119: the keyboard test uses only public headers, so it links the shipped libraries instead of a hand-kept source list.
$(OUT)/test-keyboard: $(SDK)/tests/keyboard.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $@
check-keyboard-shared: $(OUT)/test-keyboard-shared
	$(OUT)/test-keyboard-shared
check-keyboard-session: $(OUT)/test-keyboard-session
	$(OUT)/test-keyboard-session
$(OUT)/test-keyboard-session: $(SDK)/tests/keyboard-session.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $@
$(OUT)/test-keyboard-shared: $(OUT)/test-keyboard
	ln -sf test-keyboard $@
$(OUT)/hello: $(SDK)/examples/hello.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -I$(SDK)/include $< -L$(OUT) -lminpocket -o $@
lua: $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -fPIC -shared -I$(SDK)/include $(LUA_CFLAGS) \
		$(SDK)/bindings/lua/minpocket.c -L$(OUT) -lminpocket $(LUA_LIBS) -o $(OUT)/minpocket.so
clean:
	rm -f $(OUT)/test-style $(OUT)/workspace-example $(OUT)/test-components $(OUT)/libminpocket.so $(OUT)/libminpocket.so.1 $(OUT)/hello $(OUT)/minpocket.so $(OUT)/libminpocket-ui.so $(OUT)/libminpocket-ui.so.1 $(OUT)/test-ui $(OUT)/ui-example $(OUT)/task-switcher-example $(OUT)/task-manager-example $(OUT)/worker-job-example $(OUT)/test-worker-job $(OUT)/test-keyboard $(OUT)/test-keyboard-shared $(OUT)/test-keyboard-session $(OUT)/test-media $(OUT)/media-example $(OUT)/video-example
	rm -f $(OUT)/test-gallery $(OUT)/test-media-decode $(OUT)/gallery-example
	rm -f $(OUT)/test-runtime-image $(OUT)/runtime-image-example

$(OUT)/workspace-example: $(SDK)/examples/workspace.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
$(OUT)/test-components: $(SDK)/tests/components.c $(OUT)/libminpocket-ui.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-components: $(OUT)/test-components
	$(OUT)/test-components

# Charging screen (UI 1.29.0-r1, T131).
.PHONY: check-charging-screen
$(OUT)/charging-screen-example: $(SDK)/examples/charging-screen.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS) -lm
$(OUT)/test-charging-screen: $(SDK)/tests/charging-screen.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS) -lm
check-charging-screen: $(OUT)/test-charging-screen $(OUT)/charging-screen-example
	LD_LIBRARY_PATH=$(OUT) $(OUT)/test-charging-screen $(OUT)/charging-charging.ppm $(OUT)/charging-low.ppm
	LD_LIBRARY_PATH=$(OUT) $(OUT)/charging-screen-example $(OUT)/charging-screen.ppm

.PHONY: check-style
$(OUT)/media-example: $(SDK)/examples/media.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
$(OUT)/video-example: $(SDK)/examples/video.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
$(OUT)/test-media: $(SDK)/tests/media.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-media: $(OUT)/test-media
	$(OUT)/test-media

$(OUT)/test-style: $(SDK)/tests/style.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $@
# T119: checks that need fonts, icon packs and theme profiles use a test build of the SDK that reads a copied
# font/icon fixture and the source profiles in native/themes, instead of an installed /usr/share. ASSET_SDK holds it.
ASSET_SDK = $(OUT)/asset-check-sdk
ASSET_CFLAGS = $(CFLAGS) -DMP_STYLE_ASSET_ROOT=\"$(abspath $(OUT)/asset-fixtures)\" -DMP_THEME_ASSET_ROOT=\"$(NATIVE)/themes\" -DMP_THEME_USER_ROOT=\"$(abspath $(OUT)/asset-fixtures/user-themes)\"
.PHONY: asset-fixtures
asset-fixtures:
	rm -rf $(OUT)/asset-fixtures && mkdir -p $(OUT)/asset-fixtures/fonts $(OUT)/asset-fixtures/icons $(OUT)/asset-fixtures/user-themes
	cp $(NATIVE)/fonts/smooth/*.ttf $(OUT)/asset-fixtures/fonts/ && cp $(NATIVE)/icons/smooth/*.mpi $(OUT)/asset-fixtures/icons/
	chmod 0644 $(OUT)/asset-fixtures/fonts/* $(OUT)/asset-fixtures/icons/*
asset-check-%: asset-fixtures
	$(MAKE) -f $(SDK)/Makefile OUT=$(ASSET_SDK) CFLAGS='$(ASSET_CFLAGS)' $(ASSET_SDK)/$*
# The style check also needs root and a free /run/minpocket-style (root-owned policy file): run it in the builder.
check-style: asset-check-test-style
	LD_LIBRARY_PATH=$(abspath $(ASSET_SDK)) $(ASSET_SDK)/test-style

.PHONY: check-theme
$(OUT)/test-theme: $(SDK)/tests/theme.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -o $@
check-theme: asset-check-test-theme
	LD_LIBRARY_PATH=$(abspath $(ASSET_SDK)) $(ASSET_SDK)/test-theme

$(OUT)/test-document: $(SDK)/tests/document.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -pthread -o $@ $(LDFLAGS)
check-document: $(OUT)/test-document
	$(OUT)/test-document

$(OUT)/theme-example: $(SDK)/examples/theme.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -pthread -lm -o $@ $(LDFLAGS)

$(OUT)/test-scene: $(SDK)/tests/scene.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-scene: asset-check-test-scene
	python3 $(SDK)/tests/scene-fixtures.py $(OUT)/scene-fixtures
	python3 $(SDK)/../../production/compile-theme-layout.py $(SDK)/examples/list-footer.json $(OUT)/list-footer.mpl
	LD_LIBRARY_PATH=$(abspath $(ASSET_SDK)) $(ASSET_SDK)/test-scene $(OUT)/scene-fixtures
$(OUT)/test-scene-workspace: $(SDK)/tests/scene-workspace.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-scene-workspace: asset-check-test-scene-workspace
	LD_LIBRARY_PATH=$(abspath $(ASSET_SDK)) $(ASSET_SDK)/test-scene-workspace $(NATIVE)/themes
$(OUT)/scene-example: $(SDK)/examples/scene.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
$(OUT)/test-scene-system: $(SDK)/tests/scene-system.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -Wno-misleading-indentation -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-scene-system: asset-check-test-scene-system
	LD_LIBRARY_PATH=$(abspath $(ASSET_SDK)) $(ASSET_SDK)/test-scene-system $(NATIVE)/themes

$(OUT)/test-scene-themes: $(SDK)/tests/scene-themes.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-scene-themes: asset-check-test-scene-themes
	LD_LIBRARY_PATH=$(abspath $(ASSET_SDK)) $(ASSET_SDK)/test-scene-themes $(NATIVE)/themes

# Fixture generation runs on a host with Pillow, fontTools and resvg available.
$(OUT)/test-resources: $(SDK)/tests/resources.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)

$(OUT)/test-font-resource: $(SDK)/tests/font-resource.c $(NATIVE)/font-resource-check.inc | $(OUT)
	$(CC) $(CFLAGS) -Wall -Wextra -Werror $< -o $@ $(LDFLAGS)
.PHONY: check-resources
check-resources:
	python3 $(SDK)/tests/resources-fixtures.py $(abspath $(OUT)/resource-fixtures)
	$(MAKE) -f $(SDK)/Makefile OUT=$(OUT)/resource-check-sdk CFLAGS='$(CFLAGS) -DMP_STYLE_THEME_ROOT=\"$(abspath $(OUT)/resource-fixtures/compiled)\"' $(OUT)/resource-check-sdk/test-resources $(OUT)/resource-check-sdk/test-font-resource
	$(OUT)/resource-check-sdk/test-resources $(abspath $(OUT)/resource-fixtures/compiled)
	$(OUT)/resource-check-sdk/test-font-resource $(abspath $(OUT)/resource-fixtures/compiled/14/resources/font-0.ttf)

$(OUT)/test-scene-assets: $(SDK)/tests/scene-assets.c $(SDK)/ui/scene-assets.c $(UI_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -Wno-misleading-indentation -I$(SDK)/include $< -o $@
check-scene-assets: $(OUT)/test-scene-assets
	mkdir -p $(OUT)/asset-fixtures
	$(OUT)/test-scene-assets $(OUT)/asset-fixtures

$(OUT)/test-carousel: $(SDK)/tests/carousel.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@
check-carousel: $(OUT)/test-carousel
	python3 $(SDK)/../../production/compile-theme-layout.py $(SDK)/examples/carousel.json $(OUT)/carousel.mpl
	python3 $(SDK)/tests/carousel-fixtures.py $(OUT)/carousel-invalid
	$(OUT)/test-carousel $(OUT)/carousel.mpl $(OUT)/carousel-invalid

$(OUT)/test-scene-return: $(SDK)/tests/scene-return.c $(OUT)/libminpocket-ui.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-scene-return: $(OUT)/test-scene-return
	python3 $(SDK)/../../production/compile-theme-layout.py $(SDK)/tests/scene-return.json $(OUT)/scene-return.mpl
	$(OUT)/test-scene-return $(OUT)/scene-return.mpl

$(OUT)/test-scene-raster: $(SDK)/tests/scene-raster.c $(SDK)/ui/scene-raster.c $(UI_HEADERS) | $(OUT)
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -Wno-misleading-indentation -I$(SDK)/include $< -o $@
check-scene-raster: $(OUT)/test-scene-raster
	$(OUT)/test-scene-raster

.PHONY: check-shelf
$(OUT)/test-shelf: $(SDK)/tests/shelf.c $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@
check-shelf: $(OUT)/test-shelf
	python3 $(SDK)/../../production/compile-theme-layout.py $(SDK)/examples/shelf.json $(OUT)/shelf.mpl
	$(OUT)/test-shelf $(OUT)/shelf.mpl

.PHONY: check-scene-preload
$(OUT)/test-scene-preload: $(SDK)/tests/scene-preload.c $(UI_SOURCES) $(UI_HEADERS) $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -Wno-misleading-indentation -pthread -I$(SDK)/include $< $(UI_SOURCES) -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS) -lm
check-scene-preload: asset-check-test-scene-preload
	LD_LIBRARY_PATH=$(abspath $(ASSET_SDK)) $(ASSET_SDK)/test-scene-preload

UI_HEADERS += $(NATIVE)/graphics/protocol.h $(NATIVE)/graphics/upload-stage.h $(SDK)/ui/scene-gpu-shape.inc
$(OUT)/libminpocket-ui.so.1 $(OUT)/test-scene-preload: $(NATIVE)/graphics/protocol.h $(NATIVE)/graphics/upload-stage.h $(SDK)/ui/scene-gpu-shape.inc

# The fake compositor checks real descriptor uploads without a GPU or root.
$(OUT)/test-scene-gpu-assets: $(SDK)/tests/scene-gpu-assets.c $(UI_SOURCES) $(UI_HEADERS) $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -Wno-misleading-indentation -pthread -DMP_TEST_ROUND_MASK -I$(SDK)/ui -I$(SDK)/include $< $(filter-out $(SDK)/ui/scene-gpu.c,$(UI_SOURCES)) -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' $(LDFLAGS) -lm -o $@
check-scene-gpu-assets: $(OUT)/test-scene-gpu-assets
	mkdir -p $(OUT)/gpu-assets/assets
	python3 $(SDK)/../../production/compile-theme-layout.py $(SDK)/tests/scene-gpu-assets.json $(OUT)/gpu-assets/layout.mpl
	$(OUT)/test-scene-gpu-assets $(OUT)/gpu-assets

$(OUT)/startup-example: $(SDK)/examples/startup.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)

$(OUT)/runtime-image-example: $(SDK)/examples/runtime-image.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)

$(OUT)/install-request-example: $(SDK)/examples/install-request.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)

.PHONY: check-runtime-image
$(OUT)/test-runtime-image: $(SDK)/tests/runtime-image.c $(SDK)/runtime-image.c $(SDK)/startup-cache.c $(SDK)/include/minpocket-runtime-image.h | $(OUT)
	$(CC) $(CFLAGS) -Wall -Wextra -Werror $(SDK)/tests/runtime-image.c $(SDK)/startup-cache.c -o $@ $(LDFLAGS)
check-runtime-image: $(OUT)/test-runtime-image
	$(OUT)/test-runtime-image

# SDK ABI policy (abi.py): exported symbols must match abi/*.abi unless the soname major changes.
check-abi: $(OUT)/libminpocket.so.1 $(OUT)/libminpocket-ui.so.1
	python3 $(SDK)/abi.py check $(OUT)/libminpocket.so.1 $(SDK)/abi/libminpocket.so.1.abi
	python3 $(SDK)/abi.py check $(OUT)/libminpocket-ui.so.1 $(SDK)/abi/libminpocket-ui.so.1.abi

# Gallery components and still-image decoding (UI 1.28.0-r1 / SDK 1.13.0-r1, T107).
.PHONY: check-gallery check-media-decode
$(OUT)/test-gallery: $(SDK)/tests/gallery.c $(SDK)/include/minpocket-gallery.h $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-gallery: $(OUT)/test-gallery
	$(OUT)/test-gallery
$(OUT)/test-media-decode: $(SDK)/tests/media-decode.c $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
check-media-decode: $(OUT)/test-media-decode
	$(OUT)/test-media-decode
$(OUT)/gallery-example: $(SDK)/examples/gallery.c $(SDK)/include/minpocket-gallery.h $(OUT)/libminpocket-ui.so.1 $(OUT)/libminpocket.so.1
	$(CC) $(CFLAGS) -Wall -Wextra -Werror -I$(SDK)/include $< -L$(OUT) -lminpocket-ui -lminpocket -Wl,-rpath,'$$ORIGIN' -o $@ $(LDFLAGS)
