# SPDX-License-Identifier: GPL-2.0-only
CC ?= cc
OUT ?= build
SDK ?= $(OUT)/sdk
PYTHON ?= python3
CFLAGS ?= -O2
NATIVE := ../..
WARN := -Wall -Wextra -Werror -Wno-misleading-indentation
CORE := browser.c
HOST_CORE := $(CORE) $(NATIVE)/font.c $(wildcard $(NATIVE)/sdk/ui/*.c) $(wildcard $(NATIVE)/sdk/keyboard/*.c) $(NATIVE)/sdk/theme.c $(NATIVE)/sdk/client.c $(NATIVE)/sdk/transport.c $(NATIVE)/scene.c $(NATIVE)/ui.c
HEADERS := browser.h $(NATIVE)/sdk/ui/directory.h $(NATIVE)/sdk/include/minpocket-keyboard.h icons.h $(NATIVE)/button-prompts.h $(NATIVE)/button-prompts-extended.h $(NATIVE)/vendor/clay/clay.h $(NATIVE)/pixelarticons-font.generated.h $(NATIVE)/font.h $(NATIVE)/pixel.h
.PHONY: desktop package check
desktop: $(OUT)/minpocket-file-manager
package: $(OUT)/File-Manager.app $(OUT)/File-Transfers.app
check: $(OUT)/check
$(OUT):
	mkdir -p $@
$(OUT)/minpocket-file-manager: desktop.m $(HOST_CORE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(WARN) -DMP_CLAY_EXTERNAL_IMPLEMENTATION -pthread -lm -Wno-deprecated-declarations -fobjc-arc -framework Cocoa desktop.m $(HOST_CORE) -o $@
$(OUT)/check: check.c $(HOST_CORE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(WARN) -DMP_CLAY_EXTERNAL_IMPLEMENTATION check.c $(HOST_CORE) -pthread -lm -o $@
$(OUT)/app: mp1.c transfer.c transfer.h $(CORE) $(HEADERS) $(NATIVE)/sdk/include/minpocket.h $(NATIVE)/library-paths.h $(SDK)/libminpocket.so.1 $(SDK)/libminpocket-ui.so.1 | $(OUT)
	$(CC) $(CFLAGS) $(WARN) -ffunction-sections -fdata-sections mp1.c transfer.c $(CORE) -L$(SDK) -lminpocket -lminpocket-ui -Wl,--gc-sections -o $@
$(OUT)/File-Manager.app: $(OUT)/app manifest.json package.py folder-icon.mps folder-banner.mps $(NATIVE)/vendor/clay/LICENSE.md
	$(PYTHON) package.py $(OUT)/app manifest.json $@
$(OUT)/transfer-app: worker.c transfer.c copy-files.c transfer.h copy-files.h $(HEADERS) $(SDK)/libminpocket.so.1 | $(OUT)
	$(CC) $(CFLAGS) $(WARN) -ffunction-sections -fdata-sections -pthread worker.c transfer.c copy-files.c -L$(SDK) -lminpocket-ui -lminpocket -Wl,--gc-sections -o $@
$(OUT)/File-Transfers.app: $(OUT)/transfer-app transfer-manifest.json package.py $(NATIVE)/vendor/clay/LICENSE.md
	$(PYTHON) package.py $(OUT)/transfer-app transfer-manifest.json $@
