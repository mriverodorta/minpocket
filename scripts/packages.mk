# SPDX-License-Identifier: GPL-2.0-only
# Host replay of the Buildroot package recipes in production/package/*/*.mk.
#
# The recipes are included unchanged, so this build cannot drift from the
# device packages. Like Buildroot, each package builds in its own copy of
# native/ ($(@D)) and never writes into the source tree. BUILD_CMDS run for all
# three packages; the launcher's INSTALL_TARGET_CMDS also run, into
# $(BUILD)/target (fonts, icon packs, themes, licenses and programs).
#
#   make -f scripts/packages.mk BUILD=build/native
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
BUILD ?= $(ROOT)/build/native
override BUILD := $(abspath $(BUILD))

BR2_EXTERNAL_MINPOCKET_PATH := $(ROOT)/production
TARGET_CC ?= cc
TARGET_CFLAGS ?= -O2
TARGET_LDFLAGS ?=
STAGING_DIR ?= /
TARGET_DIR := $(BUILD)/target
TINYALSA_DIR ?= /usr
INSTALL ?= install
MAKE_FLAGS :=

generic-package :=
meson-package :=
include $(ROOT)/production/package/minpocket-launcher/minpocket-launcher.mk
include $(ROOT)/production/package/minpocket-ui2/minpocket-ui2.mk
include $(ROOT)/production/package/minpocket-app-platform/minpocket-app-platform.mk
include $(ROOT)/production/package/minpocket-scraper/minpocket-scraper.mk

.PHONY: all
all: $(BUILD)/minpocket-launcher/.stamp_target_installed $(BUILD)/minpocket-app-platform/.stamp_built \
	$(BUILD)/minpocket-scraper/.stamp_built

define copy-source
	rm -rf $(@D)
	mkdir -p $(@D)
	cp -R $(ROOT)/native/. $(@D)/
endef

# UI 2 headers. The launcher loads libminpocket-ui.so.2 at run time (native/system-overlay.c) and needs only its
# headers to build: taken from UI2_SOURCE (a minpocketui checkout) or fetched from the minpocketui release tag that
# production/package/minpocket-ui2 names. version.h is generated as the library's Meson build does.
UI2_SOURCE ?= $(BUILD)/minpocketui-src
UI2_INCLUDE := $(BUILD)/minpocketui-include
UI2_CORE := $(firstword $(subst -, ,$(MINPOCKET_UI2_VERSION)))
UI2_PARTS := $(subst ., ,$(UI2_CORE))
UI2_PRERELEASE := $(patsubst $(UI2_CORE)-%,%,$(filter $(UI2_CORE)-%,$(MINPOCKET_UI2_VERSION)))
override TARGET_CFLAGS += -I$(UI2_INCLUDE)

$(UI2_INCLUDE)/minpocket/ui/version.h:
	[ -d $(UI2_SOURCE)/include/minpocket/ui ] || git clone --quiet --depth 1 --branch v$(MINPOCKET_UI2_VERSION) \
		https://github.com/mriverodorta/minpocketui.git $(UI2_SOURCE)
	rm -rf $(UI2_INCLUDE)
	mkdir -p $(@D)
	cp $(UI2_SOURCE)/include/minpocket/ui/*.h $(@D)/
	sed -e 's/@MAJOR@/$(word 1,$(UI2_PARTS))/' -e 's/@MINOR@/$(word 2,$(UI2_PARTS))/' \
		-e 's/@PATCH@/$(word 3,$(UI2_PARTS))/' -e 's/@PRERELEASE@/$(UI2_PRERELEASE)/' \
		-e 's/@VERSION@/$(MINPOCKET_UI2_VERSION)/' $(UI2_SOURCE)/include/minpocket/ui/version.h.in > $@

$(BUILD)/minpocket-launcher/.stamp_built: $(UI2_INCLUDE)/minpocket/ui/version.h
	$(copy-source)
	$(MINPOCKET_LAUNCHER_BUILD_CMDS)
	touch $@

$(BUILD)/minpocket-launcher/.stamp_target_installed: $(BUILD)/minpocket-launcher/.stamp_built
	mkdir -p $(TARGET_DIR)
	$(MINPOCKET_LAUNCHER_INSTALL_TARGET_CMDS)
	touch $@

$(BUILD)/minpocket-app-platform/.stamp_built:
	$(copy-source)
	$(MINPOCKET_APP_PLATFORM_BUILD_CMDS)
	mkdir -p $(TARGET_DIR)/usr/lib
	cp $(@D)/libminpocket.so.1 $(@D)/ui-out/libminpocket-ui.so.1 $(TARGET_DIR)/usr/lib/
	touch $@

# The scraper links the shared SDK libraries installed by minpocket-app-platform.
$(BUILD)/minpocket-scraper/.stamp_built: $(BUILD)/minpocket-app-platform/.stamp_built
	$(copy-source)
	$(MINPOCKET_SCRAPER_BUILD_CMDS)
	touch $@
