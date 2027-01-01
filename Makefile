# tam-giza: pure C17 project management for Tamlinux.
# Links only the installed C system libraries, libtam (static
# libtam.a), libtam-tui for the text mode, and tam-atom for the
# window mode.
#
#   make            build build/tam-giza
#   make test       unit tests
#   make sanitize   the same tests built with ASan and UBSan
#   make install    install to PREFIX (default $HOME/.local)
#   make uninstall  remove what install put there
#   make clean      remove build/

LUA ?= lua5.5
TIMING ?= 1
export TIMING

# The timer needs Lua 5.5 with the bit and ffi modules that tam-moon installs.
# Without them, or with "make MAKE_TIMER=", the same stages run without
# progress lines, times, stall checks or the block on sudo and pkexec in tests.
ifneq ($(origin MAKE_TIMER),command line)
MAKE_TIMER  := $(LUA) $(CURDIR)/tools/make-timer.lua
ifneq ($(shell TAM_MAKE_STAGE_WAIT_FILE= $(MAKE_TIMER) wait true >/dev/null 2>&1 && echo yes),yes)
MAKE_TIMER  :=
ifeq ($(MAKELEVEL),0)
$(warning no timing, stall checks or root block: $(LUA) cannot load bit and ffi; install tam-moon)
endif
endif
endif
RUN_SESSION  = $(if $(MAKE_TIMER),$(MAKE_TIMER) session,sh -c 'shift; exec "$$@"' _)
RUN_STAGE    = $(if $(MAKE_TIMER),$(MAKE_TIMER) run,sh -c 'shift; exec "$$@"' _)
RUN_EACH     = $(if $(MAKE_TIMER),$(MAKE_TIMER) each,sh -c 'shift; for c; do sh -c "$$c" || exit 1; done' _)
# Build stages use every CPU, or share the jobs of an outer "make -j".
JOBS        ?= $(shell nproc)
PAR          = $(if $(findstring jobserver,$(MAKEFLAGS)),,-j$(JOBS))

PREFIX ?= $(HOME)/.local
BINDIR ?= $(PREFIX)/bin
B ?= build
PKG_CONFIG ?= pkg-config
VERSION := $(shell tr -d '[:space:]' < VERSION)

LIBTAM_MIN = 0.50.0
# Where libtam is: LIBTAM_PREFIX when you name it, then PKG_CONFIG_PATH, then
# the development install in ~/.local.
ifneq ($(LIBTAM_PREFIX),)
ifeq ($(wildcard $(LIBTAM_PREFIX)/lib/pkgconfig/libtam.pc),)
$(error LIBTAM_PREFIX=$(LIBTAM_PREFIX) has no lib/pkgconfig/libtam.pc)
endif
endif
export PKG_CONFIG_PATH := $(if $(LIBTAM_PREFIX),$(LIBTAM_PREFIX)/lib/pkgconfig:)$(if $(PKG_CONFIG_PATH),$(PKG_CONFIG_PATH):)$(HOME)/.local/lib/pkgconfig
ifeq ($(filter clean _clean uninstall _uninstall,$(MAKECMDGOALS)),)
LIBTAM_OK := $(shell $(PKG_CONFIG) --atleast-version=$(LIBTAM_MIN) libtam 2>/dev/null && echo yes)
ifeq ($(LIBTAM_OK),)
$(error tam-giza needs libtam $(LIBTAM_MIN) or later; install it, or add its pkg-config directory to PKG_CONFIG_PATH)
endif
LIBTAM_CFLAGS := $(shell $(PKG_CONFIG) --cflags libtam)
LIBTAM_LIBS := $(shell $(PKG_CONFIG) --libs libtam)
LIBTAM_TUI_MIN = 0.64.0
LIBTAM_TUI_OK := $(shell $(PKG_CONFIG) --atleast-version=$(LIBTAM_TUI_MIN) libtam-tui 2>/dev/null && echo yes)
ifeq ($(LIBTAM_TUI_OK),)
$(error tam-giza needs libtam-tui $(LIBTAM_TUI_MIN) or later; install it, or add its pkg-config directory to PKG_CONFIG_PATH)
endif
LIBTAM_TUI_CFLAGS := $(shell $(PKG_CONFIG) --cflags libtam-tui 2>/dev/null)
LIBTAM_TUI_LIBS := $(shell $(PKG_CONFIG) --libs libtam-tui 2>/dev/null)
# Relink when an installed static library changes.
LIBTAM_ARCHIVES := $(shell $(PKG_CONFIG) --variable=archives libtam)
LIBTAM_TUI_ARCHIVES := $(shell $(PKG_CONFIG) --variable=archives libtam-tui 2>/dev/null)
TAM_ATOM_MIN = 0.6.41
# ATOM_PREFIX is where tam-atom is, when that is not where pkg-config says. A
# staged tam-atom.pc names its final folder, so use the files by path.
ATOM_PREFIX ?= $(shell $(PKG_CONFIG) --variable=prefix tam-atom 2>/dev/null)
TAM_ATOM_OK := $(shell $(PKG_CONFIG) --atleast-version=$(TAM_ATOM_MIN) $(ATOM_PREFIX)/lib/pkgconfig/tam-atom.pc 2>/dev/null && echo yes)
ifeq ($(TAM_ATOM_OK),)
$(error tam-giza needs tam-atom $(TAM_ATOM_MIN) or later; install it, or set ATOM_PREFIX to where it is)
endif
TAM_ATOM_CFLAGS := -I$(ATOM_PREFIX)/include
TAM_ATOM_ARCHIVES := $(ATOM_PREFIX)/lib/libatom.a
TAM_ATOM_LIBS := $(TAM_ATOM_ARCHIVES) -lm
endif

TAM_PANE ?= ../tam-pane/build/tam-pane

CFLAGS ?= -O2 -g
override CFLAGS += -std=c17 -Wall -Wextra -Wpedantic -Werror -Wshadow -Wvla \
	-D_GNU_SOURCE -D_POSIX_C_SOURCE=200809L -D_FILE_OFFSET_BITS=64 \
	-DTAM_GIZA_VERSION='"$(VERSION)"' \
	-Isrc/core -Isrc/ui -Isrc/tui -Isrc/gui \
	$(LIBTAM_CFLAGS) $(LIBTAM_TUI_CFLAGS) $(TAM_ATOM_CFLAGS) \
	-ffile-prefix-map=$(CURDIR)=. -MMD -MP

CORE_SRCS = src/core/giza_model.c src/core/giza_format.c src/core/giza_store.c \
	src/core/giza_query.c
CORE_OBJS = $(patsubst src/%.c,$(B)/%.o,$(CORE_SRCS))
UI_SRCS = src/ui/giza_presenter.c
UI_OBJS = $(patsubst src/%.c,$(B)/%.o,$(UI_SRCS))
CLI_SRCS = src/cli.c
CLI_OBJS = $(patsubst src/%.c,$(B)/%.o,$(CLI_SRCS))
TUI_SRCS = src/tui/giza_tui.c
TUI_OBJS = $(patsubst src/%.c,$(B)/%.o,$(TUI_SRCS))
GUI_SRCS = src/gui/giza_gui.c
GUI_OBJS = $(patsubst src/%.c,$(B)/%.o,$(GUI_SRCS))
MAIN_OBJ = $(B)/main.o
TEST_NAMES = test_core test_query test_tui test_gui test_parity
TEST_BINS = $(addprefix $(B)/tests/,$(TEST_NAMES))
LIBS = $(LIBTAM_LIBS)

.PHONY: all _all check _check test sanitize _sanitize install _install uninstall _uninstall clean _clean

all:
	+@$(RUN_SESSION) "tam-giza: all" $(MAKE) --no-print-directory _all

_all:
	+@$(RUN_STAGE) "Build tam-giza" $(MAKE) $(PAR) --no-print-directory $(B)/tam-giza

$(MAIN_OBJ) $(CLI_OBJS) $(TUI_OBJS) $(GUI_OBJS): VERSION

$(B)/%.o: src/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c -o $@ $<

$(B)/tam-giza: $(MAIN_OBJ) $(CORE_OBJS) $(UI_OBJS) $(CLI_OBJS) $(TUI_OBJS) $(GUI_OBJS) $(LIBTAM_ARCHIVES) $(LIBTAM_TUI_ARCHIVES) $(TAM_ATOM_ARCHIVES)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(MAIN_OBJ) $(CORE_OBJS) $(UI_OBJS) $(CLI_OBJS) $(TUI_OBJS) $(GUI_OBJS) $(TAM_ATOM_LIBS) $(LIBTAM_TUI_LIBS) $(LIBS)

$(B)/tests/%: tests/%.c $(CORE_OBJS) $(LIBTAM_ARCHIVES)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(CORE_OBJS) $(LIBS)

$(B)/tests/test_tui: tests/test_tui.c $(CORE_OBJS) $(UI_OBJS) $(TUI_OBJS) $(LIBTAM_ARCHIVES) $(LIBTAM_TUI_ARCHIVES)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(CORE_OBJS) $(UI_OBJS) $(TUI_OBJS) $(LIBTAM_TUI_LIBS) $(LIBS)

$(B)/tests/test_gui: tests/test_gui.c $(CORE_OBJS) $(UI_OBJS) $(GUI_OBJS) $(LIBTAM_ARCHIVES) $(LIBTAM_TUI_ARCHIVES) $(TAM_ATOM_ARCHIVES)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(CORE_OBJS) $(UI_OBJS) $(GUI_OBJS) $(TAM_ATOM_LIBS) $(LIBTAM_TUI_LIBS) $(LIBS)

$(B)/tests/test_parity: tests/test_parity.c $(CORE_OBJS) $(UI_OBJS) $(TUI_OBJS) $(GUI_OBJS) $(LIBTAM_ARCHIVES) $(LIBTAM_TUI_ARCHIVES) $(TAM_ATOM_ARCHIVES)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $< $(CORE_OBJS) $(UI_OBJS) $(TUI_OBJS) $(GUI_OBJS) $(TAM_ATOM_LIBS) $(LIBTAM_TUI_LIBS) $(LIBS)

check:
	+@$(RUN_SESSION) "tam-giza: check" $(MAKE) --no-print-directory _check

_check:
	+@$(RUN_STAGE) "Build tam-giza and tests" $(MAKE) $(PAR) --no-print-directory $(B)/tam-giza $(TEST_BINS)
	@$(RUN_EACH) "Unit tests" $(TEST_BINS)
	@$(RUN_STAGE) "CLI tests" $(LUA) tests/test_cli.lua $(B)/tam-giza
	@$(RUN_STAGE) "Headless check" sh tests/headless.sh $(B)/tam-giza $(TAM_PANE)

test:
	+@$(RUN_SESSION) "tam-giza: test" $(MAKE) --no-print-directory _check

SAN = $(B)/sanitize
sanitize:
	+@$(RUN_SESSION) "tam-giza: sanitize" $(MAKE) --no-print-directory _sanitize

_sanitize:
	+@$(MAKE) --no-print-directory B=$(SAN) \
		CFLAGS="-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer" \
		LDFLAGS="-fsanitize=address,undefined" \
		_check

install:
	+@$(RUN_SESSION) "tam-giza: install" $(MAKE) --no-print-directory _install

_install:
	+@$(RUN_STAGE) "Build tam-giza" $(MAKE) $(PAR) --no-print-directory $(B)/tam-giza
	@$(RUN_STAGE) "Install tam-giza" install -Dm755 $(B)/tam-giza $(DESTDIR)$(BINDIR)/tam-giza

uninstall:
	+@$(RUN_SESSION) "tam-giza: uninstall" $(MAKE) --no-print-directory _uninstall

_uninstall:
	@$(RUN_STAGE) "Uninstall tam-giza" rm -f $(DESTDIR)$(BINDIR)/tam-giza

clean:
	+@$(RUN_SESSION) "tam-giza: clean" $(MAKE) --no-print-directory _clean

_clean:
	@$(RUN_STAGE) "Remove build output" rm -rf build

-include $(MAIN_OBJ:.o=.d) $(CORE_OBJS:.o=.d) $(UI_OBJS:.o=.d) $(CLI_OBJS:.o=.d) $(TUI_OBJS:.o=.d) $(GUI_OBJS:.o=.d)
