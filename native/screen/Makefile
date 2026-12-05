# SPDX-License-Identifier: GPL-2.0-only
# Portable framework archive for native/editor integration and qualification.
# The current launcher does not link or initialize this module automatically.
CC ?= cc
AR ?= ar
CFLAGS ?= -O2
OUT ?= build
HERE := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
NATIVE := $(HERE)/..
REGISTRY ?= $(HERE)/components.generated.c
SOURCES := $(HERE)/screen.c $(HERE)/components.generated.c $(NATIVE)/scene.c $(NATIVE)/style.c $(NATIVE)/ui.c $(NATIVE)/font.c
OBJECTS := $(OUT)/screen.o $(OUT)/components.generated.o $(OUT)/scene.o $(OUT)/style.o $(OUT)/ui.o $(OUT)/font.o
HEADERS := $(HERE)/screen.h $(NATIVE)/scene.h $(NATIVE)/style.h $(NATIVE)/ui.h $(NATIVE)/font.h $(NATIVE)/text-wrap.h $(NATIVE)/pixel.h
.PHONY: all check clean
all: $(OUT)/libminpocket-screen.a
$(OUT):
	mkdir -p $@
$(OUT)/screen.o: $(HERE)/screen.c $(HEADERS) | $(OUT)
	$(CC) -std=c11 $(CFLAGS) -Wall -Wextra -Werror -Wno-misleading-indentation -I$(NATIVE) -c $< -o $@
$(OUT)/components.generated.o: $(REGISTRY) $(HEADERS) | $(OUT)
	$(CC) -std=c11 $(CFLAGS) -Wall -Wextra -Werror -I$(NATIVE) -I$(HERE) -c $< -o $@
$(OUT)/%.o: $(NATIVE)/%.c $(HEADERS) | $(OUT)
	$(CC) -std=c11 $(CFLAGS) -Wall -Wextra -Werror -I$(NATIVE) -c $< -o $@
$(OUT)/libminpocket-screen.a: $(OBJECTS)
	$(AR) rcs $@ $^
check:
	$(HERE)/check.sh $(OUT)
clean:
	rm -f $(OBJECTS) $(OUT)/libminpocket-screen.a
