GARLIC_WRAP = subprojects/garlic.wrap
GARLIC_DIR := subprojects/$(shell sed -n 's/^directory = //p' $(GARLIC_WRAP))
GARLIC_MANIFEST = subprojects/packagefiles/garlic/sources.txt
GARLIC_C_SRCS := $(addprefix $(GARLIC_DIR)/,$(shell cat $(GARLIC_MANIFEST)))
GARLIC_INCLUDES = $(GARLIC_DIR)/src $(sort $(dir $(GARLIC_C_SRCS)))
GARLIC_READY = $(GARLIC_DIR)/meson.build
MESON ?= meson

R2_CFLAGS   ?= $(shell r2 -H R2_CFLAGS)
R2_LDFLAGS  ?= $(shell r2 -H R2_LDFLAGS)
R2_PLUGINS  ?= $(shell r2 -H R2_USER_PLUGINS)
R2_LIBEXT   ?= $(shell r2 -H R2_LIBEXT)
R2_INCDIR   ?= $(shell r2 -H R2_INCDIR)

CC ?= gcc
CFLAGS  = -Wall -Wextra -O2 -fPIC -fvisibility=default -std=c11
CFLAGS += -D_GNU_SOURCE -DGARLIC_NO_MAIN
CFLAGS += $(R2_CFLAGS)
CFLAGS += $(addprefix -I,$(GARLIC_INCLUDES))
CFLAGS += -Isrc

CFLAGS += -Wno-unused-variable -Wno-unused-function -Wno-unused-parameter
CFLAGS += -Wno-unused-but-set-variable -Wno-implicit-function-declaration
CFLAGS += -Wno-incompatible-pointer-types -Wno-misleading-indentation
CFLAGS += -Wno-format-security

LDFLAGS = -shared -fPIC $(R2_LDFLAGS)
LDLIBS += -lpthread

ifeq ($(R2_LIBEXT),dylib)
LDFLAGS += -dynamiclib -undefined dynamic_lookup
endif
ifeq ($(R2_LIBEXT),dll)
LDLIBS += -lws2_32
endif

PLUGIN_SRC = src/r2garlic.c src/memstream.c

GARLIC_OBJS = $(GARLIC_C_SRCS:.c=.o)
PLUGIN_OBJ  = $(PLUGIN_SRC:.c=.o)

PLUGIN = core_r2garlic.$(R2_LIBEXT)

# Binary package for r2pm -bi: plugins/ for this r2 version and platform
# R2PM_OS/ARCH/BITS require a recent r2pm; fall back to uname when missing
R2PM_OS_SH = $(shell r2pm -H R2PM_OS 2>/dev/null)
R2PM_ARCH_SH = $(shell r2pm -H R2PM_ARCH 2>/dev/null)
R2PM_BITS_SH = $(shell r2pm -H R2PM_BITS 2>/dev/null)
ifeq ($(R2PM_OS_SH),)
R2PM_OS_SH = $(shell uname -s | tr '[:upper:]' '[:lower:]' | sed -e s,darwin,darwin,)
endif
ifeq ($(R2PM_ARCH_SH),)
ifeq ($(shell uname -m),x86_64)
R2PM_ARCH_SH = x86
else ifeq ($(shell uname -m),amd64)
R2PM_ARCH_SH = x86
else ifeq ($(shell uname -m),aarch64)
R2PM_ARCH_SH = arm
else ifeq ($(shell uname -m),arm64)
R2PM_ARCH_SH = arm
else
R2PM_ARCH_SH = $(shell uname -m)
endif
endif
ifeq ($(R2PM_BITS_SH),)
ifeq ($(R2PM_ARCH_SH),x86)
R2PM_BITS_SH = 64
else ifeq ($(R2PM_ARCH_SH),arm)
R2PM_BITS_SH = 64
else
R2PM_BITS_SH = $(shell getconf LONG_BIT 2>/dev/null || echo 64)
endif
endif
BINDIST_ZIP = r2garlic-$(shell r2 -qv)-$(R2PM_OS_SH)-$(R2PM_ARCH_SH)-$(R2PM_BITS_SH).zip

.PHONY: all garlic-source bindist clean install user-install user-uninstall help test

all: $(PLUGIN)

garlic-source: $(GARLIC_READY)

$(GARLIC_READY):
	$(MESON) subprojects download garlic

# Make must know how to obtain the source prerequisites on the first build.
ifeq ($(wildcard $(GARLIC_READY)),)
$(GARLIC_C_SRCS): | $(GARLIC_READY)
endif

# r2r tests load the plugin just built, never the installed one
test: $(PLUGIN)
	cd test && R2GARLIC=$(CURDIR)/$(PLUGIN) r2r -L db

fmt:
	clang-format-radare2 src/*.c src/*.h

$(PLUGIN): $(PLUGIN_OBJ) libgarlic.a
	$(CC) $(LDFLAGS) -o $@ $(PLUGIN_OBJ) -L. -lgarlic $(LDLIBS)

libgarlic.a: $(GARLIC_OBJS) $(GARLIC_WRAP) $(GARLIC_MANIFEST)
	$(RM) $@
	ar rcs $@ $(GARLIC_OBJS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

$(PLUGIN_OBJ): src/r2garlic.h src/memstream.h $(GARLIC_WRAP) | $(GARLIC_READY)

ifeq ($(R2_LIBEXT),dll)
clean:
	del /Q $(GARLIC_OBJS) $(PLUGIN_OBJ) libgarlic.a $(PLUGIN) 2>nul || exit 0
else
clean:
	rm -f $(GARLIC_OBJS) $(PLUGIN_OBJ) libgarlic.a $(PLUGIN)
endif

ifeq ($(R2_LIBEXT),dll)
user-install: $(PLUGIN)
	if not exist "$(R2_PLUGINS)" mkdir "$(R2_PLUGINS)"
	copy $(PLUGIN) "$(R2_PLUGINS)\\"

user-uninstall:
	if exist "$(R2_PLUGINS)\\core_r2garlic.$(R2_LIBEXT)" del "$(R2_PLUGINS)\\core_r2garlic.$(R2_LIBEXT)"
else
user-install: $(PLUGIN)
	mkdir -p $(R2_PLUGINS)
	cp -f $(PLUGIN) $(R2_PLUGINS)/

user-uninstall:
	rm -f $(R2_PLUGINS)/core_r2garlic.$(R2_LIBEXT)
endif

bindist: $(PLUGIN)
	rm -rf build/bindist $(BINDIST_ZIP)
	mkdir -p build/bindist/plugins
	cp -f $(PLUGIN) build/bindist/plugins/
	cd build/bindist && zip -q -r $(CURDIR)/$(BINDIST_ZIP) plugins
	rm -rf build/bindist

help:
	@echo "r2garlic - Garlic DEX/Dalvik decompiler plugin for radare2"
	@echo ""
	@echo "Targets:"
	@echo "  all            Build the plugin (default)"
	@echo "  garlic-source  Download the pinned Garlic sources"
	@echo "  clean          Remove build artifacts"
	@echo "  bindist        Create the r2pm binary package zip (plugins only)"
	@echo "  user-install   Install plugin to radare2 user plugins directory"
	@echo "  user-uninstall Remove plugin from radare2 user plugins directory"
	@echo ""
	@echo "Variables:"
	@echo "  CC             C compiler (default: gcc)"
	@echo "  R2_CFLAGS      radare2 C flags (from r2 -H)"
	@echo "  R2_LDFLAGS     radare2 link flags (from r2 -H)"
	@echo "  R2_PLUGINS     radare2 plugin directory (from r2 -H)"
	@echo ""
	@echo "Usage:"
	@echo "  make"
	@echo "  make user-install"
	@echo "  make bindist"
	@echo "  r2 classes.dex -c 'pd:G'"
