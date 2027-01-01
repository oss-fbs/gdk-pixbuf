# Copyright (C) 2026 Randy Butler
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU Lesser General Public License as published
# by the Free Software Foundation; either version 2.1 of the License, or
# (at your option) any later version.
#
# Build the C gdk-pixbuf library with make, gcc, and pkg-config.
# No Meson, Ninja, or Python is required. No Rust is required.
#
#   make                  library, loaders, and tools in ./build
#   make test             run the C tests
#   make install          install under $(DESTDIR)$(PREFIX)
#   make asan             ASan/UBSan build in ./build-asan; does not install
#   make asan-test        run the tests under that build
#   make fuzz             libFuzzer binaries in ./build-fuzz; needs clang
#   make clean            remove the build directories
#
# PREFIX defaults to /usr/local and is compiled into the library. DESTDIR is
# prepended only at install time. Without DESTDIR, install refuses /, /usr,
# and /usr/local. Stage a package with DESTDIR set:
#
#   make PREFIX=/usr DESTDIR=/tmp/stage install
#
# WITH_SVG and WITH_AVIF default to on. Set either to 0, no, or off to skip
# that loader. librsvg and libavif are required only when the loader is on.
#
# WITH_INTROSPECTION defaults to on when g-ir-scanner is installed, and off
# otherwise. Set it to 0, no, or off to skip. The C build does not run it
# unless the scanner is found. No Rust is required.
#
# WITH_CXX defaults to off. Set it to 1 to build the optional C++ wrapper.
# The wrapper calls the C library. A C++ compiler is required only then.
#
# Documentation is the static HTML and man pages in docs/. No generator.

PREFIX ?= /usr/local
DESTDIR ?=
WITH_SVG ?= 1
WITH_AVIF ?= 1
WITH_CXX ?= 0
BUILD ?= build
CC ?= gcc
CXX ?= g++
CFLAGS ?= -O2 -g

ifeq ($(filter 0 no off false NO OFF,$(WITH_SVG)),)
WITH_SVG_ENABLED := 1
endif
ifeq ($(filter 0 no off false NO OFF,$(WITH_AVIF)),)
WITH_AVIF_ENABLED := 1
endif
ifeq ($(filter 0 no off false NO OFF,$(WITH_CXX)),)
WITH_CXX_ENABLED := 1
endif

G_IR_SCANNER := $(shell command -v g-ir-scanner 2>/dev/null)
G_IR_COMPILER := $(shell command -v g-ir-compiler 2>/dev/null)
ifeq ($(origin WITH_INTROSPECTION),undefined)
WITH_INTROSPECTION := $(if $(G_IR_SCANNER),1,0)
endif
ifeq ($(filter 0 no off false NO OFF,$(WITH_INTROSPECTION)),)
ifeq ($(SANITIZE)$(FUZZ),)
ifneq ($(and $(G_IR_SCANNER),$(G_IR_COMPILER)),)
WITH_INTROSPECTION_ENABLED := 1
endif
endif
endif

VERSION := 2.44.8
SOVERSION := 0
LIBVERSION := 0.4400.8
BINARY_VERSION := 2.10.0

DEPS_PREFIX := $(CURDIR)/deps/prefix
DEPS_LIBDIR := $(DEPS_PREFIX)/lib
PC := PKG_CONFIG_PATH=$(DEPS_LIBDIR)/pkgconfig:$(PKG_CONFIG_PATH) pkg-config

LIBDIR := $(PREFIX)/lib
BINDIR := $(PREFIX)/bin
INCLUDEDIR := $(PREFIX)/include/gdk-pixbuf-2.0/gdk-pixbuf
LOCALEDIR := $(PREFIX)/share/locale
LOADERDIR := $(LIBDIR)/gdk-pixbuf-2.0/$(BINARY_VERSION)/loaders
GIRDIR := $(PREFIX)/share/gir-1.0
TYPELIBDIR := $(LIBDIR)/girepository-1.0

GLIB_CFLAGS := $(shell $(PC) --cflags glib-2.0 gobject-2.0 gmodule-no-export-2.0 gio-2.0)
GLIB_LIBS := $(shell $(PC) --libs glib-2.0 gobject-2.0 gmodule-no-export-2.0 gio-2.0)
PNG_CFLAGS := $(shell $(PC) --cflags libpng)
PNG_LIBS := $(shell $(PC) --libs libpng)
JPEG_CFLAGS := $(shell $(PC) --cflags libjpeg)
JPEG_LIBS := $(shell $(PC) --libs libjpeg)
TIFF_CFLAGS := $(shell $(PC) --cflags libtiff-4)
TIFF_LIBS := $(shell $(PC) --libs libtiff-4)
WEBP_CFLAGS := $(shell $(PC) --cflags libwebp libwebpdemux)
WEBP_LIBS := $(shell $(PC) --libs libwebp libwebpdemux)
WEBP_TEST_CFLAGS := $(shell $(PC) --cflags libwebp libwebpdemux libwebpmux)
WEBP_TEST_LIBS := $(shell $(PC) --libs libwebp libwebpdemux libwebpmux)
ifeq ($(WITH_AVIF_ENABLED),1)
AVIF_CFLAGS := $(shell $(PC) --cflags libavif)
AVIF_LIBS := $(shell $(PC) --libs libavif)
endif
ifeq ($(WITH_SVG_ENABLED),1)
RSVG_CFLAGS := $(shell $(PC) --cflags librsvg-2.0)
RSVG_LIBS := $(shell $(PC) --libs-only-L --libs-only-l librsvg-2.0)
endif

WARN := -Wall -Wpointer-arith -Wformat=2 -Wstrict-prototypes -Wnested-externs \
	-Wold-style-definition -Wdeclaration-after-statement -Wunused -Wcast-align \
	-Wmissing-noreturn -Wmissing-format-attribute -Wlogical-op \
	-fno-strict-aliasing -Wno-int-conversion -Wno-uninitialized \
	-Wno-discarded-qualifiers -Werror=undef -Werror=implicit -Werror=nonnull \
	-Werror=init-self -Werror=main -Werror=missing-braces -Werror=sequence-point \
	-Werror=return-type -Werror=trigraphs -Werror=array-bounds \
	-Werror=write-strings -Werror=address -Werror=int-to-pointer-cast \
	-Werror=pointer-to-int-cast -Werror=empty-body

SAN_FLAGS :=
SAN_LDFLAGS :=
TOOL_EXTRA_LIBS :=
ifeq ($(SANITIZE),1)
SAN_FLAGS += -fsanitize=address,undefined -fno-omit-frame-pointer
SAN_LDFLAGS += -fsanitize=address,undefined
endif
ifeq ($(FUZZ),1)
SAN_FLAGS += -fsanitize=fuzzer-no-link -fno-sanitize=function
FUZZ_RT := $(shell $(CC) -print-file-name=libclang_rt.fuzzer_no_main-x86_64.a)
TOOL_EXTRA_LIBS += -rdynamic $(FUZZ_RT) -lstdc++ -pthread
endif

CPPFLAGS += -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -D_XOPEN_SOURCE=700 \
	-DG_LOG_STRUCTURED=1 -DG_LOG_DOMAIN=\"GdkPixbuf\" \
	-DGDK_PIXBUF_ENABLE_BACKEND \
	-DGDK_PIXBUF_PREFIX=\"$(abspath $(PREFIX))\" \
	-DGDK_PIXBUF_LOCALEDIR=\"$(abspath $(LOCALEDIR))\" \
	-DGDK_PIXBUF_LIBDIR=\"$(abspath $(LIBDIR))\" \
	-DGDK_PIXBUF_BINARY_VERSION=\"$(BINARY_VERSION)\" \
	-DPIXBUF_LIBDIR=\"$(abspath $(LOADERDIR))\" \
	-DBUILT_MODULES_DIR=\"$(abspath $(BUILD))\"

LIB_CFLAGS := -std=gnu99 -fPIC -fvisibility=hidden $(WARN) $(CFLAGS) $(SAN_FLAGS) \
	$(CPPFLAGS) -DGDK_PIXBUF_COMPILATION $(GLIB_CFLAGS) \
	-I$(BUILD) -I$(BUILD)/gdk-pixbuf -I. -Igdk-pixbuf -Igdk-pixbuf/pixops
TEST_CFLAGS := -std=gnu99 $(WARN) $(CFLAGS) $(SAN_FLAGS) $(CPPFLAGS) \
	$(GLIB_CFLAGS) -I$(BUILD) -I$(BUILD)/gdk-pixbuf -I. -Igdk-pixbuf -Itests

GEN_HDRS := $(BUILD)/config.h $(BUILD)/gdk-pixbuf/gdk-pixbuf-features.h
LIB_SONAME := $(BUILD)/libgdk_pixbuf-2.0.so.$(LIBVERSION)
LIB_LINK := $(BUILD)/libgdk_pixbuf-2.0.so
CXX_SOVERSION := 0
CXX_LIBVERSION := 0.0.0
CXX_SONAME := $(BUILD)/libgdk_pixbuf_cxx-2.0.so.$(CXX_LIBVERSION)
CXX_LINK := $(BUILD)/libgdk_pixbuf_cxx-2.0.so

LIB_OBJS := \
	$(BUILD)/obj/gdk-pixbuf.o \
	$(BUILD)/obj/gdk-pixbuf-animation.o \
	$(BUILD)/obj/gdk-pixbuf-data.o \
	$(BUILD)/obj/gdk-pixbuf-io.o \
	$(BUILD)/obj/gdk-pixbuf-loader.o \
	$(BUILD)/obj/gdk-pixbuf-scale.o \
	$(BUILD)/obj/gdk-pixbuf-simple-anim.o \
	$(BUILD)/obj/gdk-pixbuf-scaled-anim.o \
	$(BUILD)/obj/gdk-pixbuf-util.o \
	$(BUILD)/obj/gdk-pixdata.o \
	$(BUILD)/obj/gdk-pixbuf-enum-types.o \
	$(BUILD)/obj/gdk-pixbuf-marshal.o \
	$(BUILD)/obj/pixops.o

MODULES := \
	$(BUILD)/libpixbufloader-png.so \
	$(BUILD)/libpixbufloader-jpeg.so \
	$(BUILD)/libpixbufloader-gif.so \
	$(BUILD)/libpixbufloader-tiff.so \
	$(BUILD)/libpixbufloader-ani.so \
	$(BUILD)/libpixbufloader-bmp.so \
	$(BUILD)/libpixbufloader-icns.so \
	$(BUILD)/libpixbufloader-ico.so \
	$(BUILD)/libpixbufloader-pnm.so \
	$(BUILD)/libpixbufloader-qtif.so \
	$(BUILD)/libpixbufloader-tga.so \
	$(BUILD)/libpixbufloader-xbm.so \
	$(BUILD)/libpixbufloader-xpm.so \
	$(BUILD)/libpixbufloader-webp.so

ifeq ($(WITH_AVIF_ENABLED),1)
MODULES += $(BUILD)/libpixbufloader-avif.so
endif
ifeq ($(WITH_SVG_ENABLED),1)
MODULES += $(BUILD)/libpixbufloader-svg.so
endif

TOOLS := \
	$(BUILD)/gdk-pixbuf-query-loaders \
	$(BUILD)/gdk-pixbuf-csource \
	$(BUILD)/gdk-pixbuf-pixdata

PLAIN_TESTS := \
	pixbuf-construction animation pixbuf-icon-serialize pixbuf-fail \
	pixbuf-icc pixbuf-gif pixbuf-dpi pixbuf-threads pixbuf-stream \
	pixbuf-gif-circular-table pixbuf-save pixbuf-scale pixbuf-scale-two-step \
	pixbuf-readonly-to-mutable pixbuf-composite pixbuf-jpeg pixbuf-xpm \
	pixbuf-ico-palette pixbuf-area-updated pixbuf-short-gif-write \
	pixbuf-reftest pixbuf-randomly-modified
RESOURCE_TESTS := pixbuf-pixdata pixbuf-resource cve-2015-4491
EXTRA_TESTS := pixbuf-webp
ifeq ($(WITH_SVG_ENABLED),1)
EXTRA_TESTS += pixbuf-svg
endif
ifeq ($(WITH_AVIF_ENABLED),1)
EXTRA_TESTS += pixbuf-avif
endif
ALL_TESTS := $(PLAIN_TESTS) $(RESOURCE_TESTS) $(EXTRA_TESTS)
TEST_BINS := $(addprefix $(BUILD)/tests/,$(ALL_TESTS))

RUNTIME := LD_LIBRARY_PATH=$(abspath $(BUILD)):$(DEPS_LIBDIR)
TEST_ENV := G_TEST_SRCDIR=$(CURDIR)/tests G_TEST_BUILDDIR=$(abspath $(BUILD))/tests \
	GDK_PIXBUF_MODULE_FILE=$(abspath $(BUILD))/loaders.cache \
	LD_LIBRARY_PATH=$(abspath $(BUILD)):$(DEPS_LIBDIR)
UNSET_PRELOAD :=
ifeq ($(SANITIZE),1)
TEST_ENV += ASAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_summary=1:allocator_may_return_null=1:max_allocation_size_mb=100:soft_rss_limit_mb=512
TEST_ENV += UBSAN_OPTIONS=halt_on_error=1:abort_on_error=1:print_summary=1:print_stacktrace=1
UNSET_PRELOAD := env -u LD_PRELOAD
endif

.PHONY: all check-deps test install asan asan-test fuzz fuzz-bins clean

all: check-deps $(LIB_SONAME) $(MODULES) $(TOOLS) $(BUILD)/loaders.cache
ifeq ($(WITH_INTROSPECTION_ENABLED),1)
all: $(BUILD)/GdkPixbuf-2.0.typelib $(BUILD)/GdkPixdata-2.0.typelib
endif
ifeq ($(WITH_CXX_ENABLED),1)
all: $(CXX_SONAME)
endif

check-deps:
	@$(PC) --exists glib-2.0 gobject-2.0 gmodule-no-export-2.0 gio-2.0 libpng libjpeg libtiff-4 libwebp libwebpdemux libwebpmux
ifeq ($(WITH_SVG_ENABLED),1)
	@$(PC) --exists 'librsvg-2.0 >= 2.63'
endif
ifeq ($(WITH_AVIF_ENABLED),1)
	@$(PC) --exists libavif
endif

$(BUILD) $(BUILD)/obj $(BUILD)/gdk-pixbuf $(BUILD)/tests $(BUILD)/fuzz:
	mkdir -p $@

$(BUILD)/config.h: | $(BUILD)
	@{ \
	  echo '/* Generated by the Makefile. */'; \
	  echo '#pragma once'; \
	  echo '#define GDK_PIXBUF_USE_GIO_MIME 1'; \
	  echo '#define GETTEXT_PACKAGE "gdk-pixbuf"'; \
	  echo '#define HAVE_BIND_TEXTDOMAIN_CODESET 1'; \
	  echo '#define HAVE_LRINT 1'; \
	  echo '#define HAVE_PROGRESSIVE_JPEG'; \
	  echo '#define HAVE_READLINK 1'; \
	  echo '#define HAVE_ROUND 1'; \
	  echo '#define HAVE_SETRLIMIT 1'; \
	  echo '#define HAVE_SIGSETJMP'; \
	  echo '#define HAVE_SYS_RESOURCE_H 1'; \
	  echo '#define HAVE_SYS_TIME_H 1'; \
	  echo '#define HAVE_UNISTD_H 1'; \
	  echo '#define OS_LINUX 1'; \
	  echo '#define USE_GMODULE'; \
	  echo '#define _GDK_PIXBUF_EXTERN __attribute__((visibility("default"))) extern'; \
	} > $@

$(BUILD)/gdk-pixbuf/gdk-pixbuf-features.h: gdk-pixbuf/gdk-pixbuf-features.h.in | $(BUILD)/gdk-pixbuf
	sed -e 's/@GDK_PIXBUF_MAJOR@/2/' \
	    -e 's/@GDK_PIXBUF_MINOR@/44/' \
	    -e 's/@GDK_PIXBUF_MICRO@/8/' \
	    -e 's/@GDK_PIXBUF_VERSION@/$(VERSION)/' $< > $@

$(BUILD)/obj/%.o: gdk-pixbuf/%.c $(GEN_HDRS) | $(BUILD)/obj
	$(CC) $(LIB_CFLAGS) $(EXTRA_CFLAGS) -c -o $@ $<

$(BUILD)/obj/pixops.o: gdk-pixbuf/pixops/pixops.c $(GEN_HDRS) | $(BUILD)/obj
	$(CC) $(LIB_CFLAGS) -c -o $@ $<

$(BUILD)/obj/io-png.o: EXTRA_CFLAGS := $(PNG_CFLAGS)
$(BUILD)/obj/io-jpeg.o: EXTRA_CFLAGS := $(JPEG_CFLAGS)
$(BUILD)/obj/io-tiff.o: EXTRA_CFLAGS := $(TIFF_CFLAGS)
$(BUILD)/obj/io-webp.o: EXTRA_CFLAGS := $(WEBP_CFLAGS)
ifeq ($(WITH_AVIF_ENABLED),1)
$(BUILD)/obj/io-avif.o: EXTRA_CFLAGS := $(AVIF_CFLAGS)
endif
ifeq ($(WITH_SVG_ENABLED),1)
$(BUILD)/obj/io-svg.o: EXTRA_CFLAGS := $(RSVG_CFLAGS)
endif

$(LIB_SONAME): $(LIB_OBJS)
	$(CC) -shared -o $@ $(LIB_OBJS) $(SAN_LDFLAGS) $(GLIB_LIBS) -lm \
	  -Wl,-soname,libgdk_pixbuf-2.0.so.$(SOVERSION) \
	  -Wl,-Bsymbolic -Wl,-z,relro -Wl,-z,now
	ln -sfn libgdk_pixbuf-2.0.so.$(LIBVERSION) $(BUILD)/libgdk_pixbuf-2.0.so.$(SOVERSION)
	ln -sfn libgdk_pixbuf-2.0.so.$(SOVERSION) $(LIB_LINK)

# $(1) module name, $(2) objects, $(3) extra libs
define MODULE_RULE
$(BUILD)/libpixbufloader-$(1).so: $(2) $(LIB_SONAME)
	$$(CC) -shared -o $$@ $(2) $$(SAN_LDFLAGS) \
	  -L$(BUILD) -lgdk_pixbuf-2.0 $(3) $$(GLIB_LIBS) \
	  -Wl,-z,relro -Wl,-z,now
endef

$(eval $(call MODULE_RULE,png,$(BUILD)/obj/io-png.o,$(PNG_LIBS)))
$(eval $(call MODULE_RULE,jpeg,$(BUILD)/obj/io-jpeg.o,$(JPEG_LIBS)))
$(eval $(call MODULE_RULE,gif,$(BUILD)/obj/io-gif.o $(BUILD)/obj/io-gif-animation.o $(BUILD)/obj/lzw.o,))
$(eval $(call MODULE_RULE,tiff,$(BUILD)/obj/io-tiff.o,$(TIFF_LIBS)))
$(eval $(call MODULE_RULE,ani,$(BUILD)/obj/io-ani.o $(BUILD)/obj/io-ani-animation.o,))
$(eval $(call MODULE_RULE,bmp,$(BUILD)/obj/io-bmp.o,))
$(eval $(call MODULE_RULE,icns,$(BUILD)/obj/io-icns.o,))
$(eval $(call MODULE_RULE,ico,$(BUILD)/obj/io-ico.o,))
$(eval $(call MODULE_RULE,pnm,$(BUILD)/obj/io-pnm.o,))
$(eval $(call MODULE_RULE,qtif,$(BUILD)/obj/io-qtif.o,))
$(eval $(call MODULE_RULE,tga,$(BUILD)/obj/io-tga.o $(BUILD)/obj/gdk-pixbuf-buffer-queue.o,))
$(eval $(call MODULE_RULE,xbm,$(BUILD)/obj/io-xbm.o,))
$(eval $(call MODULE_RULE,xpm,$(BUILD)/obj/io-xpm.o,))
$(eval $(call MODULE_RULE,webp,$(BUILD)/obj/io-webp.o,$(WEBP_LIBS)))
ifeq ($(WITH_AVIF_ENABLED),1)
$(eval $(call MODULE_RULE,avif,$(BUILD)/obj/io-avif.o,$(AVIF_LIBS)))
endif
ifeq ($(WITH_SVG_ENABLED),1)
$(eval $(call MODULE_RULE,svg,$(BUILD)/obj/io-svg.o,$(RSVG_LIBS)))
endif

$(BUILD)/gdk-pixbuf-query-loaders: gdk-pixbuf/queryloaders.c $(LIB_SONAME)
	$(CC) $(LIB_CFLAGS) -o $@ gdk-pixbuf/queryloaders.c $(SAN_LDFLAGS) \
	  -L$(BUILD) -lgdk_pixbuf-2.0 $(GLIB_LIBS) $(TOOL_EXTRA_LIBS)

$(BUILD)/gdk-pixbuf-csource: gdk-pixbuf/gdk-pixbuf-csource.c $(LIB_SONAME)
	$(CC) $(LIB_CFLAGS) -o $@ gdk-pixbuf/gdk-pixbuf-csource.c $(SAN_LDFLAGS) \
	  -L$(BUILD) -lgdk_pixbuf-2.0 $(GLIB_LIBS) $(TOOL_EXTRA_LIBS)

$(BUILD)/gdk-pixbuf-pixdata: gdk-pixbuf/gdk-pixbuf-pixdata.c $(LIB_SONAME)
	$(CC) $(LIB_CFLAGS) -o $@ gdk-pixbuf/gdk-pixbuf-pixdata.c $(SAN_LDFLAGS) \
	  -L$(BUILD) -lgdk_pixbuf-2.0 $(GLIB_LIBS) $(TOOL_EXTRA_LIBS)

$(BUILD)/loaders.cache: $(MODULES) $(BUILD)/gdk-pixbuf-query-loaders
	$(RUNTIME) $(BUILD)/gdk-pixbuf-query-loaders $(MODULES) > $@

PIXBUF_GIR_SOURCES := \
	gdk-pixbuf/gdk-pixbuf.c \
	gdk-pixbuf/gdk-pixbuf-animation.c \
	gdk-pixbuf/gdk-pixbuf-data.c \
	gdk-pixbuf/gdk-pixbuf-io.c \
	gdk-pixbuf/gdk-pixbuf-loader.c \
	gdk-pixbuf/gdk-pixbuf-scale.c \
	gdk-pixbuf/gdk-pixbuf-simple-anim.c \
	gdk-pixbuf/gdk-pixbuf-scaled-anim.c \
	gdk-pixbuf/gdk-pixbuf-util.c \
	gdk-pixbuf/gdk-pixdata.c \
	gdk-pixbuf/gdk-pixbuf-enum-types.c \
	gdk-pixbuf/gdk-pixbuf.h \
	gdk-pixbuf/gdk-pixbuf-animation.h \
	gdk-pixbuf/gdk-pixbuf-core.h \
	gdk-pixbuf/gdk-pixbuf-io.h \
	gdk-pixbuf/gdk-pixbuf-loader.h \
	gdk-pixbuf/gdk-pixbuf-macros.h \
	gdk-pixbuf/gdk-pixbuf-simple-anim.h \
	gdk-pixbuf/gdk-pixbuf-transform.h \
	gdk-pixbuf/gdk-pixbuf-enum-types.h \
	$(BUILD)/gdk-pixbuf/gdk-pixbuf-features.h

PIXDATA_GIR_SOURCES := \
	gdk-pixbuf/gdk-pixdata.c \
	gdk-pixbuf/gdk-pixdata.h

GIR_SCANNER_FLAGS := \
	--quiet \
	--no-libtool \
	--warn-all \
	-DGDK_PIXBUF_COMPILATION \
	-DGDK_PIXBUF_ENABLE_BACKEND \
	--cflags-begin \
	-I$(abspath $(BUILD)) \
	-I$(abspath $(BUILD))/gdk-pixbuf \
	-I$(CURDIR) \
	-Igdk-pixbuf \
	-Igdk-pixbuf/pixops \
	$(GLIB_CFLAGS) \
	--cflags-end \
	--identifier-prefix=Gdk \
	--symbol-prefix=gdk \
	--library=gdk_pixbuf-2.0 \
	--library-path=$(abspath $(BUILD)) \
	--pkg-export=gdk-pixbuf-2.0

$(BUILD)/GdkPixbuf-2.0.gir: $(LIB_SONAME) $(PIXBUF_GIR_SOURCES)
	$(RUNTIME) $(G_IR_SCANNER) $(GIR_SCANNER_FLAGS) \
	  --namespace=GdkPixbuf --nsversion=2.0 \
	  --include=GModule-2.0 --include=Gio-2.0 \
	  --c-include=gdk-pixbuf/gdk-pixbuf.h \
	  --output=$@ \
	  $(PIXBUF_GIR_SOURCES)

$(BUILD)/GdkPixdata-2.0.gir: $(BUILD)/GdkPixbuf-2.0.gir $(LIB_SONAME) $(PIXDATA_GIR_SOURCES)
	$(RUNTIME) $(G_IR_SCANNER) $(GIR_SCANNER_FLAGS) \
	  --namespace=GdkPixdata --nsversion=2.0 \
	  --include=GdkPixbuf-2.0 \
	  --add-include-path=$(abspath $(BUILD)) \
	  --include-uninstalled=$(abspath $(BUILD))/GdkPixbuf-2.0.gir \
	  --c-include=gdk-pixbuf/gdk-pixdata.h \
	  --output=$@ \
	  $(PIXDATA_GIR_SOURCES)

$(BUILD)/GdkPixbuf-2.0.typelib: $(BUILD)/GdkPixbuf-2.0.gir
	$(G_IR_COMPILER) --includedir=$(abspath $(BUILD)) --output=$@ $<

$(BUILD)/GdkPixdata-2.0.typelib: $(BUILD)/GdkPixdata-2.0.gir $(BUILD)/GdkPixbuf-2.0.typelib
	$(G_IR_COMPILER) --includedir=$(abspath $(BUILD)) --output=$@ $<

$(BUILD)/obj/gdk-pixbuf-cxx.o: gdk-pixbuf-cxx/gdk-pixbuf-cxx.cpp \
		gdk-pixbuf-cxx/gdk-pixbuf-cxx.h $(GEN_HDRS) | $(BUILD)/obj
	$(CXX) -std=c++17 -fPIC -fvisibility=hidden -Wall -Wextra -Werror=return-type \
	  $(CFLAGS) $(SAN_FLAGS) $(GLIB_CFLAGS) \
	  -I$(BUILD) -I$(BUILD)/gdk-pixbuf -I. -Igdk-pixbuf \
	  -c -o $@ gdk-pixbuf-cxx/gdk-pixbuf-cxx.cpp

$(CXX_SONAME): $(BUILD)/obj/gdk-pixbuf-cxx.o $(LIB_SONAME)
	$(CXX) -shared -o $@ $(BUILD)/obj/gdk-pixbuf-cxx.o $(SAN_LDFLAGS) \
	  -L$(BUILD) -lgdk_pixbuf-2.0 $(GLIB_LIBS) \
	  -Wl,-soname,libgdk_pixbuf_cxx-2.0.so.$(CXX_SOVERSION) \
	  -Wl,-z,relro -Wl,-z,now
	ln -sfn libgdk_pixbuf_cxx-2.0.so.$(CXX_LIBVERSION) $(BUILD)/libgdk_pixbuf_cxx-2.0.so.$(CXX_SOVERSION)
	ln -sfn libgdk_pixbuf_cxx-2.0.so.$(CXX_SOVERSION) $(CXX_LINK)

$(BUILD)/obj/test-common.o: tests/test-common.c $(GEN_HDRS) | $(BUILD)/obj
	$(CC) $(TEST_CFLAGS) -c -o $@ $<

$(BUILD)/tests/pixbuf-webp: EXTRA_CFLAGS := $(WEBP_TEST_CFLAGS)
$(BUILD)/tests/pixbuf-webp: EXTRA_LIBS := $(WEBP_TEST_LIBS)
$(BUILD)/tests/pixbuf-avif: EXTRA_CFLAGS := $(AVIF_CFLAGS)
$(BUILD)/tests/pixbuf-avif: EXTRA_LIBS := $(AVIF_LIBS)
$(BUILD)/tests/pixbuf-pixdata $(BUILD)/tests/pixbuf-resource $(BUILD)/tests/cve-2015-4491: EXTRA_OBJS := $(BUILD)/obj/resources.o
$(BUILD)/tests/pixbuf-pixdata $(BUILD)/tests/pixbuf-resource $(BUILD)/tests/cve-2015-4491: $(BUILD)/obj/resources.o

$(BUILD)/tests/%: tests/%.c $(BUILD)/obj/test-common.o $(LIB_SONAME) | $(BUILD)/tests
	$(CC) $(TEST_CFLAGS) $(EXTRA_CFLAGS) -o $@ tests/$*.c $(BUILD)/obj/test-common.o $(EXTRA_OBJS) \
	  $(SAN_LDFLAGS) -L$(BUILD) -lgdk_pixbuf-2.0 $(EXTRA_LIBS) $(GLIB_LIBS) -lm \
	  -Wl,-rpath,$(abspath $(BUILD))

$(BUILD)/tests/resources.c: tests/resources.gresource.xml $(BUILD)/loaders.cache $(BUILD)/gdk-pixbuf-pixdata | $(BUILD)/tests
	GDK_PIXBUF_PIXDATA=$(abspath $(BUILD))/gdk-pixbuf-pixdata \
	GDK_PIXBUF_MODULE_FILE=$(abspath $(BUILD))/loaders.cache \
	LD_LIBRARY_PATH=$(abspath $(BUILD)):$(DEPS_LIBDIR) \
	glib-compile-resources --generate-source --sourcedir=$(CURDIR)/tests --target=$@ $<

$(BUILD)/obj/resources.o: $(BUILD)/tests/resources.c $(GEN_HDRS) | $(BUILD)/obj
	$(CC) $(TEST_CFLAGS) -c -o $@ $<

test: $(TEST_BINS) $(BUILD)/loaders.cache
	@fail=0; \
	cd $(abspath $(BUILD))/tests && \
	for t in $(addprefix $(abspath $(BUILD))/tests/,$(ALL_TESTS)); do \
	  printf 'RUN %s\n' "$$t"; \
	  if ! $(UNSET_PRELOAD) $(TEST_ENV) "$$t"; then \
	    printf 'FAIL %s\n' "$$t"; fail=1; \
	  fi; \
	done; \
	exit $$fail

# Compiled-in paths use PREFIX. DESTDIR is an install-time staging root.
ifeq ($(DESTDIR),)
STAGE :=
else
STAGE := $(abspath $(DESTDIR))
endif
STAGE_LIBDIR := $(STAGE)$(LIBDIR)
STAGE_BINDIR := $(STAGE)$(BINDIR)
STAGE_INCLUDEDIR := $(STAGE)$(INCLUDEDIR)
STAGE_LOADERDIR := $(STAGE)$(LOADERDIR)
STAGE_GIRDIR := $(STAGE)$(GIRDIR)
STAGE_TYPELIBDIR := $(STAGE)$(TYPELIBDIR)

HEADERS := \
	gdk-pixbuf/gdk-pixbuf.h \
	gdk-pixbuf/gdk-pixbuf-animation.h \
	gdk-pixbuf/gdk-pixbuf-core.h \
	gdk-pixbuf/gdk-pixbuf-io.h \
	gdk-pixbuf/gdk-pixbuf-loader.h \
	gdk-pixbuf/gdk-pixbuf-macros.h \
	gdk-pixbuf/gdk-pixbuf-simple-anim.h \
	gdk-pixbuf/gdk-pixbuf-transform.h \
	gdk-pixbuf/gdk-pixdata.h \
	gdk-pixbuf/gdk-pixbuf-enum-types.h \
	gdk-pixbuf/gdk-pixbuf-marshal.h

install: all
	@if [ -z '$(DESTDIR)' ]; then \
	  case '$(abspath $(PREFIX))' in \
	    /|/usr|/usr/local) \
	      echo 'refusing to install into $(abspath $(PREFIX)) without DESTDIR'; \
	      exit 1;; \
	  esac; \
	fi
	mkdir -p $(STAGE_LIBDIR)/pkgconfig $(STAGE_LOADERDIR) $(STAGE_BINDIR) $(STAGE_INCLUDEDIR)
	install -m 755 $(LIB_SONAME) $(STAGE_LIBDIR)/
	ln -sfn libgdk_pixbuf-2.0.so.$(LIBVERSION) $(STAGE_LIBDIR)/libgdk_pixbuf-2.0.so.$(SOVERSION)
	ln -sfn libgdk_pixbuf-2.0.so.$(SOVERSION) $(STAGE_LIBDIR)/libgdk_pixbuf-2.0.so
	install -m 755 $(MODULES) $(STAGE_LOADERDIR)/
	install -m 755 $(TOOLS) $(STAGE_BINDIR)/
	install -m 644 $(HEADERS) $(BUILD)/gdk-pixbuf/gdk-pixbuf-features.h $(STAGE_INCLUDEDIR)/
	set -o pipefail; LD_LIBRARY_PATH=$(abspath $(BUILD)):$(DEPS_LIBDIR) \
	  $(BUILD)/gdk-pixbuf-query-loaders $(STAGE_LOADERDIR)/libpixbufloader-*.so \
	  | awk -v d='$(STAGE)' 'd != "" { \
	      out = ""; \
	      while ((i = index($$0, d)) > 0) { \
	        out = out substr($$0, 1, i - 1); \
	        $$0 = substr($$0, i + length(d)); \
	      } \
	      $$0 = out $$0; \
	    } { print }' \
	  > $(STAGE_LIBDIR)/gdk-pixbuf-2.0/$(BINARY_VERSION)/loaders.cache
	chmod 644 $(STAGE_LIBDIR)/gdk-pixbuf-2.0/$(BINARY_VERSION)/loaders.cache
	@{ \
	  echo 'prefix=$(abspath $(PREFIX))'; \
	  echo 'libdir=$${prefix}/lib'; \
	  echo 'includedir=$${prefix}/include'; \
	  echo 'gdk_pixbuf_binary_version=$(BINARY_VERSION)'; \
	  echo 'gdk_pixbuf_binarydir=$${libdir}/gdk-pixbuf-2.0/$${gdk_pixbuf_binary_version}'; \
	  echo 'gdk_pixbuf_moduledir=$${gdk_pixbuf_binarydir}/loaders'; \
	  echo 'gdk_pixbuf_cache_file=$${gdk_pixbuf_binarydir}/loaders.cache'; \
	  echo 'Name: GdkPixbuf'; \
	  echo 'Description: Image loading and scaling'; \
	  echo 'Version: $(VERSION)'; \
	  echo 'Requires: gobject-2.0 gio-2.0'; \
	  echo 'Libs: -L$${libdir} -lgdk_pixbuf-2.0'; \
	  echo 'Cflags: -I$${includedir}/gdk-pixbuf-2.0'; \
	} > $(STAGE_LIBDIR)/pkgconfig/gdk-pixbuf-2.0.pc
	chmod 644 $(STAGE_LIBDIR)/pkgconfig/gdk-pixbuf-2.0.pc
	@if [ -f $(BUILD)/GdkPixbuf-2.0.gir ] && [ -f $(BUILD)/GdkPixdata-2.0.gir ] \
	    && [ -f $(BUILD)/GdkPixbuf-2.0.typelib ] && [ -f $(BUILD)/GdkPixdata-2.0.typelib ]; then \
	  mkdir -p $(STAGE_GIRDIR) $(STAGE_TYPELIBDIR); \
	  install -m 644 $(BUILD)/GdkPixbuf-2.0.gir $(BUILD)/GdkPixdata-2.0.gir $(STAGE_GIRDIR)/; \
	  install -m 644 $(BUILD)/GdkPixbuf-2.0.typelib $(BUILD)/GdkPixdata-2.0.typelib $(STAGE_TYPELIBDIR)/; \
	fi
ifeq ($(WITH_CXX_ENABLED),1)
	install -m 755 $(CXX_SONAME) $(STAGE_LIBDIR)/
	ln -sfn libgdk_pixbuf_cxx-2.0.so.$(CXX_LIBVERSION) $(STAGE_LIBDIR)/libgdk_pixbuf_cxx-2.0.so.$(CXX_SOVERSION)
	ln -sfn libgdk_pixbuf_cxx-2.0.so.$(CXX_SOVERSION) $(STAGE_LIBDIR)/libgdk_pixbuf_cxx-2.0.so
	install -m 644 gdk-pixbuf-cxx/gdk-pixbuf-cxx.h $(STAGE_INCLUDEDIR)/
	@{ \
	  echo 'prefix=$(abspath $(PREFIX))'; \
	  echo 'libdir=$${prefix}/lib'; \
	  echo 'includedir=$${prefix}/include'; \
	  echo 'Name: GdkPixbuf C++'; \
	  echo 'Description: C++ wrappers for the image loading library'; \
	  echo 'Version: $(VERSION)'; \
	  echo 'Requires: gdk-pixbuf-2.0'; \
	  echo 'Libs: -L$${libdir} -lgdk_pixbuf_cxx-2.0'; \
	  echo 'Cflags: -I$${includedir}/gdk-pixbuf-2.0'; \
	} > $(STAGE_LIBDIR)/pkgconfig/gdk-pixbuf-cxx-2.0.pc
	chmod 644 $(STAGE_LIBDIR)/pkgconfig/gdk-pixbuf-cxx-2.0.pc
endif

asan:
	$(MAKE) BUILD=build-asan SANITIZE=1 WITH_INTROSPECTION=0 all

asan-test:
	$(MAKE) BUILD=build-asan SANITIZE=1 test

FUZZ_BINS := \
	$(BUILD)/fuzz/fuzz-png $(BUILD)/fuzz/fuzz-jpeg $(BUILD)/fuzz/fuzz-gif \
	$(BUILD)/fuzz/fuzz-tiff $(BUILD)/fuzz/fuzz-bmp $(BUILD)/fuzz/fuzz-ico \
	$(BUILD)/fuzz/fuzz-xpm $(BUILD)/fuzz/fuzz-xbm $(BUILD)/fuzz/fuzz-pnm \
	$(BUILD)/fuzz/fuzz-tga $(BUILD)/fuzz/fuzz-webp \
	$(BUILD)/fuzz/fuzz-ani $(BUILD)/fuzz/fuzz-icns \
	$(BUILD)/fuzz/fuzz-qtif

ifeq ($(WITH_AVIF_ENABLED),1)
FUZZ_BINS += $(BUILD)/fuzz/fuzz-avif
endif
ifeq ($(WITH_SVG_ENABLED),1)
FUZZ_BINS += $(BUILD)/fuzz/fuzz-svg
endif

$(BUILD)/fuzz/fuzz-png: FUZZ_FORMAT := png
$(BUILD)/fuzz/fuzz-jpeg: FUZZ_FORMAT := jpeg
$(BUILD)/fuzz/fuzz-gif: FUZZ_FORMAT := gif
$(BUILD)/fuzz/fuzz-tiff: FUZZ_FORMAT := tiff
$(BUILD)/fuzz/fuzz-bmp: FUZZ_FORMAT := bmp
$(BUILD)/fuzz/fuzz-ico: FUZZ_FORMAT := ico
$(BUILD)/fuzz/fuzz-xpm: FUZZ_FORMAT := legacy-xpm
$(BUILD)/fuzz/fuzz-xbm: FUZZ_FORMAT := xbm
$(BUILD)/fuzz/fuzz-pnm: FUZZ_FORMAT := pnm
$(BUILD)/fuzz/fuzz-tga: FUZZ_FORMAT := tga
$(BUILD)/fuzz/fuzz-webp: FUZZ_FORMAT := webp
$(BUILD)/fuzz/fuzz-avif: FUZZ_FORMAT := avif
$(BUILD)/fuzz/fuzz-svg: FUZZ_FORMAT := svg
$(BUILD)/fuzz/fuzz-ani: FUZZ_FORMAT := ani
$(BUILD)/fuzz/fuzz-icns: FUZZ_FORMAT := icns
$(BUILD)/fuzz/fuzz-qtif: FUZZ_FORMAT := qtif

$(BUILD)/fuzz/fuzz-%: fuzz/pixbuf-loader-fuzzer.c $(LIB_SONAME) | $(BUILD)/fuzz
	$(CC) $(TEST_CFLAGS) -DFUZZ_FORMAT='"$(FUZZ_FORMAT)"' -o $@ fuzz/pixbuf-loader-fuzzer.c \
	  $(SAN_LDFLAGS) -fsanitize=fuzzer -L$(BUILD) -lgdk_pixbuf-2.0 $(GLIB_LIBS) \
	  -Wl,-rpath,$(abspath $(BUILD))

fuzz-bins: $(FUZZ_BINS)

fuzz:
	@command -v clang >/dev/null 2>&1 || { echo "make fuzz needs clang and libFuzzer"; exit 1; }
	$(MAKE) BUILD=build-fuzz CC=clang SANITIZE=1 FUZZ=1 WITH_INTROSPECTION=0 all fuzz-bins

clean:
	rm -rf build build-asan build-fuzz
