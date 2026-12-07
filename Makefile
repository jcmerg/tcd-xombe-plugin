# SPDX-License-Identifier: GPL-3.0-or-later
#
# xombe, a codec plugin for tcd (urfd-ng)
#
#   make                      (downloads and builds xombe in ./xombe-<version> the first time)
#   make check                (loads the plugin and runs each codec, see tests/smoke.cpp)
#   sudo make install         (to /usr/local/lib/tcd/)
# tcd.ini then loads it:
#   CodecPlugin = /usr/local/lib/tcd/xombe_codec.so
#
# xombe is linked into the plugin statically, XOMBE= is where build-xombe.sh
# installed it; make clean leaves it there. Its version is VER= in
# build-xombe.sh. CFLAGS, CXXFLAGS, CPPFLAGS and LDFLAGS from the environment
# or the command line are taken (the default is -O2), WERROR=1 makes warnings
# errors, DESTDIR= installs into a staging directory.

# CodecPlugin.h: the copy here, or TCD=/path/to/urfd-ng/tcd for the one of a checkout
TCD ?= .
XOMBE_VER := $(shell sed -n 's/^VER=//p' build-xombe.sh)
XOMBE ?= xombe-$(XOMBE_VER)/install
PREFIX ?= /usr/local
PLUGINDIR ?= $(PREFIX)/lib/tcd

CXXFLAGS ?= -O2
CPPFLAGS ?=
LDFLAGS ?=
override CXXFLAGS += -Wall -Wextra -std=c++17 -fPIC -MMD -MP
override CPPFLAGS += -I$(TCD) -I$(XOMBE)/include
ifeq ($(WERROR),1)
override CXXFLAGS += -Werror
endif
OBJS = xombe_plugin.o
PLUGIN = xombe_codec.so

all : $(PLUGIN)

# only tcd_codec_plugin leaves the plugin, xombe's own symbols stay inside; an
# undefined symbol shows when linking rather than in tcd's dlopen
ifeq ($(shell uname -s),Darwin)
LDEXPORT = -Wl,-exported_symbol,_tcd_codec_plugin
else
LDEXPORT = -Wl,--version-script=plugin.map -Wl,--no-undefined
endif

$(PLUGIN) : $(OBJS) $(XOMBE)/lib/libxombe.a plugin.map
	$(CXX) $(LDFLAGS) -shared $(OBJS) $(XOMBE)/lib/libxombe.a -o $@ $(LDEXPORT) -lm

# xombe first: its headers come with its install (also with make -j)
xombe_plugin.o : xombe_plugin.cpp $(TCD)/CodecPlugin.h Makefile | $(XOMBE)/lib/libxombe.a
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -fvisibility=hidden -c $< -o $@

# without xombe: fetch and build it here (the default location only)
$(XOMBE)/lib/libxombe.a :
	@[ "$(XOMBE)" = "xombe-$(XOMBE_VER)/install" ] || { echo "xombe is missing in $(XOMBE) (XOMBE=)" >&2; exit 1; }
	./build-xombe.sh

# dlopen is in libSystem on macOS and libdl on Linux
tests/smoke : tests/smoke.cpp $(TCD)/CodecPlugin.h
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $< -o $@ $(LDFLAGS) $(if $(filter Darwin,$(shell uname -s)),,-ldl)

# the plugin as tcd loads it; in tcd/plugins/<name>/ of an urfd-ng checkout the
# copy of CodecPlugin.h must also be tcd's
check : $(PLUGIN) tests/smoke
	./tests/smoke ./$(PLUGIN)
	@[ ! -f ../../CodecPlugin.h ] || cmp CodecPlugin.h ../../CodecPlugin.h || { echo "CodecPlugin.h differs from ../../CodecPlugin.h (tcd's)" >&2; exit 1; }

clean :
	$(RM) -r *.o *.d $(PLUGIN) tests/smoke tests/*.d *.dSYM tests/*.dSYM

install : $(PLUGIN)
	install -d "$(DESTDIR)$(PLUGINDIR)"
	install -m 0755 $(PLUGIN) "$(DESTDIR)$(PLUGINDIR)/"

uninstall :
	$(RM) "$(DESTDIR)$(PLUGINDIR)/$(PLUGIN)"

.PHONY : all check clean install uninstall

-include *.d tests/*.d
