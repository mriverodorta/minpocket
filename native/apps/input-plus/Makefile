# SPDX-License-Identifier: GPL-2.0-only
CC ?= cc
OUT ?= build
SDK ?= $(OUT)/sdk
TARGET_CC ?= $(CC)
PYTHON ?= python3
CFLAGS ?= -O2
NATIVE := ../..
WARN := -Wall -Wextra -Werror
CORE := model.c view.c $(NATIVE)/ui.c
HEADERS := $(NATIVE)/sdk/include/minpocket-controls.h model.h view.h $(NATIVE)/stick-calibration.h $(NATIVE)/vendor/clay/clay.h \
           $(NATIVE)/font.h $(NATIVE)/ui.h $(NATIVE)/button-prompts.h $(NATIVE)/button-prompts-extended.h \
           $(NATIVE)/pixelarticons-font.generated.h $(NATIVE)/sdk/include/minpocket.h
LINK := -ffunction-sections -fdata-sections -Wl,--gc-sections
.PHONY: preview package
preview: $(OUT)/preview
	$(OUT)/preview $(OUT)
	$(PYTHON) png.py $(OUT)
package: $(OUT)/Input-Plus.app
$(OUT):
	mkdir -p $@
$(OUT)/preview: preview.c $(CORE) $(HEADERS) | $(OUT)
	$(CC) $(CFLAGS) $(WARN) $(LINK) preview.c $(CORE) $(NATIVE)/font.c $(NATIVE)/sdk/ui/controls.c $(NATIVE)/sdk/ui/clay-layout.c $(NATIVE)/sdk/ui/document.c $(NATIVE)/sdk/ui/form.c $(NATIVE)/sdk/theme.c -pthread -lm -o $@
$(OUT)/app: app.c $(CORE) $(HEADERS) $(SDK)/libminpocket.so.1 $(SDK)/libminpocket-ui.so.1 | $(OUT)
	$(TARGET_CC) $(CFLAGS) $(WARN) $(LINK) app.c $(CORE) -L$(SDK) -lminpocket-ui -lminpocket -lm -o $@
$(OUT)/Input-Plus.app: $(OUT)/app manifest.json package.py banner.mps $(NATIVE)/vendor/clay/LICENSE.md
	$(PYTHON) package.py $(OUT)/app manifest.json $@
