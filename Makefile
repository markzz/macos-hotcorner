PREFIX  ?= $(HOME)/.local
BINDIR   = $(PREFIX)/bin
PLISTDIR = $(HOME)/Library/LaunchAgents
LABEL    = com.user.hotcorner

CC      = clang
CFLAGS  = -Wall -Wextra -O2
LDFLAGS = -framework ApplicationServices

SRC = hotcorner.c
BIN = hotcorner

all: $(BIN)

$(BIN): $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

install: $(BIN)
	install -d $(BINDIR)
	install -m 755 $(BIN) $(BINDIR)/$(BIN)
	install -d $(PLISTDIR)
	sed 's|__BINPATH__|$(BINDIR)/$(BIN)|' $(LABEL).plist > $(PLISTDIR)/$(LABEL).plist
	launchctl bootout gui/$$(id -u) $(PLISTDIR)/$(LABEL).plist 2>/dev/null || true
	launchctl bootstrap gui/$$(id -u) $(PLISTDIR)/$(LABEL).plist

uninstall:
	launchctl bootout gui/$$(id -u) $(PLISTDIR)/$(LABEL).plist 2>/dev/null || true
	rm -f $(BINDIR)/$(BIN)
	rm -f $(PLISTDIR)/$(LABEL).plist

clean:
	rm -f $(BIN)

.PHONY: all install uninstall clean
