# libspect - Dynamic Library Inspector Makefile

CC := gcc
CFLAGS := -Wall -Wextra -O2 -g -fPIC -I./src
LDFLAGS_SO := -shared -ldl
LDFLAGS_BIN := 

SRCDIR := src
BINDIR := bin

AUDIT_LIB := $(BINDIR)/libspect_audit.so
LIBSPECT := $(BINDIR)/libspect

.PHONY: all clean test test-tree help dirs

all: dirs $(AUDIT_LIB) $(LIBSPECT)

dirs:
	@mkdir -p $(BINDIR)

$(AUDIT_LIB): $(SRCDIR)/spect_audit.c $(SRCDIR)/libspect.h
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS_SO)

$(LIBSPECT): $(SRCDIR)/spect_main.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS_BIN)

test: all
	@echo "=== Text Mode ==="
	@$(LIBSPECT) /bin/echo hello 2>&1 | head -8
	@echo ""
	@echo "=== JSON Mode ==="
	@$(LIBSPECT) --format=json /bin/echo test 2>&1 | head -5

test-tree: all
	@echo "=== Tree Mode ==="
	@$(LIBSPECT) --tree /bin/ls /tmp 2>&1 | head -30

clean:
	rm -rf $(BINDIR)

help:
	@echo "libspect - Dynamic Library Inspector"
	@echo ""
	@echo "Build:"
	@echo "  make           - Build all targets"
	@echo "  make clean     - Remove artifacts"
	@echo ""
	@echo "Usage:"
	@echo "  ./bin/libspect /bin/target              # List mode"
	@echo "  ./bin/libspect --tree /bin/target       # Tree mode"  
	@echo "  ./bin/libspect --format=json /bin/target"
