CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -Wpedantic -pthread
LDLIBS  ?= -pthread
LDLIBS  += $(shell pkg-config --libs ncursesw 2>/dev/null || echo -lncursesw)
PREFIX  ?= /usr/local
BINDIR   = $(PREFIX)/bin
MANDIR  ?= $(PREFIX)/share/man

HAVE_OPENSSL := $(shell pkg-config --exists openssl && echo yes)
ifeq ($(HAVE_OPENSSL),yes)
CFLAGS  += -DUSE_OPENSSL $(shell pkg-config --cflags openssl)
LDLIBS  += $(shell pkg-config --libs openssl)
endif

WITH_FUN ?= 0
ifeq ($(WITH_FUN),1)
FUN_CPPFLAGS ?=
FUN_LDLIBS   ?= -lfun_core -lm
CPPFLAGS     += -DWITH_FUN $(FUN_CPPFLAGS)
LDLIBS       += $(FUN_LDLIBS)
endif

irc9: irc9.c .irc9-with-fun-$(WITH_FUN)
	$(CC) $(CPPFLAGS) $(CFLAGS) -D_DARWIN_C_SOURCE -o $@ $< $(LDLIBS)

.irc9-with-fun-$(WITH_FUN):
	rm -f .irc9-with-fun-*
	touch $@

# Preserve the feature flags of an already-built binary.
install: irssi2irc9 irc9.1
	@if [ ! -f irc9 ]; then $(MAKE) irc9; fi
	install -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)/man1"
	install -m 755 irc9 "$(DESTDIR)$(BINDIR)/irc9"
	install -m 755 irssi2irc9 "$(DESTDIR)$(BINDIR)/irssi2irc9"
	install -m 644 irc9.1 "$(DESTDIR)$(MANDIR)/man1/irc9.1"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/irc9"
	rm -f "$(DESTDIR)$(BINDIR)/irssi2irc9"
	rm -f "$(DESTDIR)$(MANDIR)/man1/irc9.1"

clean:
	rm -f irc9 .irc9-with-fun-*

.PHONY: clean install uninstall
