# SPDX-License-Identifier: GPL-2.0-only
# Screenshots app (T107). `package` cross-builds Screenshots.app against the SDK libraries in SDK (built here with
# TARGET_CC when missing); `check` and `preview` run on the build host against a host build of the same SDK.
CC ?= cc
OUT ?= build
SDK ?= $(OUT)/sdk
HOST_SDK ?= $(OUT)/host-sdk
TARGET_CC ?= $(CC)
PYTHON ?= python3
CFLAGS ?= -O2
NATIVE := ../..
WARN := -Wall -Wextra -Werror
CORE := model.c view.c
HEADERS := model.h view.h $(NATIVE)/sdk/include/minpocket-gallery.h $(NATIVE)/sdk/include/minpocket-media.h \
           $(NATIVE)/sdk/include/minpocket-ui.h $(NATIVE)/sdk/include/minpocket.h $(NATIVE)/library-paths.h
LINK := -ffunction-sections -fdata-sections -Wl,--gc-sections
.PHONY: package check preview
package: $(OUT)/Screenshots.app
check: $(OUT)/check
	$(OUT)/check
preview: $(OUT)/preview
	rm -rf $(OUT)/preview-images
	$(OUT)/preview $(OUT)/preview-images
	$(PYTHON) art.py preview $(OUT)/preview-images
$(OUT):
	mkdir -p $@
$(SDK)/libminpocket.so.1 $(SDK)/libminpocket-ui.so.1:
	$(MAKE) -C $(NATIVE)/sdk CC="$(TARGET_CC)" OUT=$(abspath $(SDK)) $(abspath $(SDK))/libminpocket-ui.so.1
$(HOST_SDK)/libminpocket.so.1 $(HOST_SDK)/libminpocket-ui.so.1:
	$(MAKE) -C $(NATIVE)/sdk CC="$(CC)" OUT=$(abspath $(HOST_SDK)) $(abspath $(HOST_SDK))/libminpocket-ui.so.1
$(OUT)/app: app.c $(CORE) $(HEADERS) $(SDK)/libminpocket.so.1 $(SDK)/libminpocket-ui.so.1 | $(OUT)
	$(TARGET_CC) $(CFLAGS) $(WARN) $(LINK) app.c $(CORE) -L$(SDK) -lminpocket-ui -lminpocket -o $@
$(OUT)/Screenshots.app: $(OUT)/app manifest.json package.py art.py $(NATIVE)/vendor/clay/LICENSE.md
	$(PYTHON) package.py $(OUT)/app manifest.json $@
$(OUT)/check: check.c $(CORE) $(HEADERS) $(HOST_SDK)/libminpocket.so.1 $(HOST_SDK)/libminpocket-ui.so.1 | $(OUT)
	$(CC) $(CFLAGS) $(WARN) check.c $(CORE) -L$(HOST_SDK) -lminpocket-ui -lminpocket -Wl,-rpath,$(abspath $(HOST_SDK)) -o $@
$(OUT)/preview: preview.c $(CORE) $(HEADERS) $(HOST_SDK)/libminpocket.so.1 $(HOST_SDK)/libminpocket-ui.so.1 | $(OUT)
	$(CC) $(CFLAGS) $(WARN) preview.c $(CORE) -L$(HOST_SDK) -lminpocket-ui -lminpocket -Wl,-rpath,$(abspath $(HOST_SDK)) -o $@
