.POSIX:
.SUFFIXES:

include config.mk
include modules.mk

VPATH = src

# flags for compiling
EVECPPFLAGS = -I. -DWLR_USE_UNSTABLE -D_POSIX_C_SOURCE=200809L \
	-DVERSION=\"$(VERSION)\" -DDATADIR=\"$(DATADIR)\" $(XWAYLAND)
EVEDEVCFLAGS = -g -Wpedantic -Wall -Wextra -Wdeclaration-after-statement \
	-Wno-unused-parameter -Wshadow -Wunused-macros -Werror=strict-prototypes \
	-Werror=implicit -Werror=return-type -Werror=incompatible-pointer-types \
	-Wfloat-conversion

# CFLAGS / LDFLAGS
PKGS      = wayland-server xkbcommon libinput fcft pixman-1 $(XLIBS)
LUA_PKGS  = lua
LOOMCFLAGS = `$(PKG_CONFIG) --cflags $(PKGS) $(LUA_PKGS)` $(WLR_INCS) $(EVEMODULES) $(EVECPPFLAGS) $(EVEDEVCFLAGS) $(CFLAGS)
LDLIBS    = `$(PKG_CONFIG) --libs $(PKGS) $(LUA_PKGS)` $(WLR_LIBS) -lm $(LIBS)

all: loom rice-snapshots
loom: loom.o util.o luaconfig.o titlebar_text.o menu.o
	$(CC) loom.o util.o luaconfig.o titlebar_text.o menu.o $(LOOMCFLAGS) $(LDFLAGS) $(LDLIBS) -o $@
rice-snapshots: ricesnapshots.o
	$(CC) ricesnapshots.o `$(PKG_CONFIG) --cflags lua` $(LDFLAGS) `$(PKG_CONFIG) --libs lua` -o $@
loom.o: loom.c client.h luaconfig.h configmacros.h titlebar_text.h menu.h config.mk \
	cursor-shape-v1-protocol.h pointer-constraints-unstable-v1-protocol.h \
	wlr-layer-shell-unstable-v1-protocol.h \
	wlr-output-power-management-unstable-v1-protocol.h xdg-shell-protocol.h \
	tablet-v2-protocol.h
luaconfig.o: luaconfig.c luaconfig.h
titlebar_text.o: titlebar_text.c titlebar_text.h
menu.o: menu.c menu.h luaconfig.h titlebar_text.h util.h
util.o: util.c util.h
ricesnapshots.o: ricesnapshots.c
	$(CC) $(CPPFLAGS) $(EVECPPFLAGS) $(EVEDEVCFLAGS) `$(PKG_CONFIG) --cflags lua` $(CFLAGS) -o $@ -c $<

# wayland-scanner is a tool which generates C headers and rigging for Wayland
# protocols, which are specified in XML. wlroots requires you to rig these up
# to your build system yourself and provide them in the include path.
WAYLAND_SCANNER   = `$(PKG_CONFIG) --variable=wayland_scanner wayland-scanner`
WAYLAND_PROTOCOLS = `$(PKG_CONFIG) --variable=pkgdatadir wayland-protocols`

cursor-shape-v1-protocol.h:
	$(WAYLAND_SCANNER) enum-header \
		$(WAYLAND_PROTOCOLS)/staging/cursor-shape/cursor-shape-v1.xml $@
pointer-constraints-unstable-v1-protocol.h:
	$(WAYLAND_SCANNER) enum-header \
		$(WAYLAND_PROTOCOLS)/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml $@
wlr-layer-shell-unstable-v1-protocol.h:
	$(WAYLAND_SCANNER) enum-header \
		protocols/wlr-layer-shell-unstable-v1.xml $@
wlr-output-power-management-unstable-v1-protocol.h:
	$(WAYLAND_SCANNER) server-header \
		protocols/wlr-output-power-management-unstable-v1.xml $@
xdg-shell-protocol.h:
	$(WAYLAND_SCANNER) server-header \
		$(WAYLAND_PROTOCOLS)/stable/xdg-shell/xdg-shell.xml $@
# tablet-input
tablet-v2-protocol.h:
	$(WAYLAND_SCANNER) server-header \
		$(WAYLAND_PROTOCOLS)/unstable/tablet/tablet-unstable-v2.xml $@
# tablet-input end
clean:
	rm -f loom rice-snapshots eve *.o *-protocol.h eve-*.tar.gz

dist: clean
	mkdir -p loom-$(VERSION)
	mkdir -p loom-$(VERSION)/src
	cp -R LICENSE* Makefile config.lua customization.lua menu.lua rice-snapshots.lua \
		config.mk modules.mk protocols loom.desktop \
		loom-$(VERSION)
	cp -R src/loom.c src/client.h src/util.c src/util.h \
		src/luaconfig.c src/luaconfig.h src/configmacros.h \
		src/titlebar_text.c src/titlebar_text.h \
		src/menu.c src/menu.h \
		src/ricesnapshots.c \
		loom-$(VERSION)/src/
	tar -caf loom-$(VERSION).tar.gz loom-$(VERSION)

	rm -rf loom-$(VERSION)

install: loom rice-snapshots

	mkdir -p $(DESTDIR)$(PREFIX)/bin
	rm -f $(DESTDIR)$(PREFIX)/bin/loom $(DESTDIR)$(PREFIX)/bin/rice-snapshots
	cp -f loom $(DESTDIR)$(PREFIX)/bin
	cp -f rice-snapshots $(DESTDIR)$(PREFIX)/bin
	chmod 755 $(DESTDIR)$(PREFIX)/bin/loom $(DESTDIR)$(PREFIX)/bin/rice-snapshots
	mkdir -p $(DESTDIR)$(MANDIR)/man1
	mkdir -p $(DESTDIR)$(DATADIR)/wayland-sessions
	cp -f loom.desktop $(DESTDIR)$(DATADIR)/wayland-sessions/loom.desktop
	chmod 644 $(DESTDIR)$(DATADIR)/wayland-sessions/loom.desktop
uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/loom $(DESTDIR)$(PREFIX)/bin/rice-snapshots \
		$(DESTDIR)$(DATADIR)/wayland-sessions/loom.desktop

.SUFFIXES: .c .o
.c.o:
	$(CC) $(CPPFLAGS) $(LOOMCFLAGS) -o $@ -c $<
