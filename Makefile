# shipbill: backend static library, two frontends (terminal and web), unit tests.
#
#   make            build build/shipbill (terminal) and build/shipbill-web (browser)
#   make test       build and run the unit tests
#   make run        start the terminal program
#   make web        start the web server at http://localhost:8080
#   make clean      remove build/
#
# On Windows with MinGW-w64, run mingw32-make instead of make. Works from PowerShell, cmd or Git Bash.

# make's built-in default is CC=cc, which MinGW does not ship; use gcc unless CC was set on purpose.
ifeq ($(origin CC),default)
  CC := gcc
endif
CFLAGS  ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic -Wshadow -Wmissing-prototypes -Wstrict-prototypes

BUILD   := build

ifeq ($(OS),Windows_NT)
  EXE := .exe
  SOCKET_LIBS := -lws2_32
  # mingw32-make runs recipes with cmd.exe unless a POSIX sh is on PATH (Git Bash, MSYS2), and $(SHELL) does not
  # say which. cmd.exe echoes $0 back literally; sh replaces it with its own name.
  ifeq ($(shell echo $$0),$$0)
    MKDIR = if not exist $(subst /,\,$(1)) mkdir $(subst /,\,$(1))
    RMDIR = if exist $(subst /,\,$(1)) rmdir /s /q $(subst /,\,$(1))
  else
    MKDIR = mkdir -p $(1)
    RMDIR = rm -rf $(1)
  endif
else
  EXE :=
  MKDIR = mkdir -p $(1)
  RMDIR = rm -rf $(1)
endif

BACKEND_SRC  := $(wildcard backend/src/*.c)
TERMINAL_SRC := $(wildcard frontend/terminal/*.c)
WEB_SRC      := $(wildcard frontend/web/src/*.c)
TEST_SRC     := $(wildcard tests/*.c)
WEB_TEST_SRC := $(wildcard tests/web/*.c)

objects = $(patsubst %.c,$(BUILD)/%.o,$(1))
BACKEND_OBJ  := $(call objects,$(BACKEND_SRC))
TERMINAL_OBJ := $(call objects,$(TERMINAL_SRC))
WEB_OBJ      := $(call objects,$(WEB_SRC))
TEST_OBJ     := $(call objects,$(TEST_SRC))
WEB_TEST_OBJ := $(call objects,$(WEB_TEST_SRC))
# The web tests reuse the web frontend's code, minus its main().
WEB_LIB_OBJ  := $(filter-out $(BUILD)/frontend/web/src/main.o,$(WEB_OBJ))

LIB       := $(BUILD)/libshipbill.a
APP       := $(BUILD)/shipbill$(EXE)
WEB       := $(BUILD)/shipbill-web$(EXE)
TESTS     := $(BUILD)/shipbill_tests$(EXE)
WEB_TESTS := $(BUILD)/shipbill_web_tests$(EXE)

# Each frontend sees the backend's public headers and its own folder, never the other frontend's.
$(BUILD)/backend/%.o:           CPPFLAGS += -Ibackend/include
$(BUILD)/frontend/terminal/%.o: CPPFLAGS += -Ibackend/include -Ifrontend/terminal
$(BUILD)/frontend/web/%.o:      CPPFLAGS += -Ibackend/include -Ifrontend/web/src
$(BUILD)/tests/%.o:             CPPFLAGS += -Ibackend/include
$(BUILD)/tests/web/%.o:         CPPFLAGS += -Ibackend/include -Ifrontend/web/src

.PHONY: all test run web clean

all: $(APP) $(WEB)

$(LIB): $(BACKEND_OBJ)
	$(AR) rcs $@ $^

$(APP): $(TERMINAL_OBJ) $(LIB)
	$(CC) $(CFLAGS) -o $@ $(TERMINAL_OBJ) $(LIB)

$(WEB): $(WEB_OBJ) $(LIB)
	$(CC) $(CFLAGS) -o $@ $(WEB_OBJ) $(LIB) $(SOCKET_LIBS)

$(TESTS): $(TEST_OBJ) $(LIB)
	$(CC) $(CFLAGS) -o $@ $(TEST_OBJ) $(LIB)

$(WEB_TESTS): $(WEB_TEST_OBJ) $(WEB_LIB_OBJ) $(LIB)
	$(CC) $(CFLAGS) -o $@ $(WEB_TEST_OBJ) $(WEB_LIB_OBJ) $(LIB) $(SOCKET_LIBS)

# -MMD -MP writes a .d file next to each object, so editing a header rebuilds what includes it.
$(BUILD)/%.o: %.c
	@$(call MKDIR,$(dir $@))
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

test: $(TESTS) $(WEB_TESTS)
	$(TESTS)
	$(WEB_TESTS)

run: $(APP)
	$(APP)

web: $(WEB)
	$(WEB)

clean:
	@$(call RMDIR,$(BUILD))

-include $(BACKEND_OBJ:.o=.d) $(TERMINAL_OBJ:.o=.d) $(WEB_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(WEB_TEST_OBJ:.o=.d)
