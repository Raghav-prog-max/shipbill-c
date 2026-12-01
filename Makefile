# shipbill: backend static library + terminal frontend + unit tests.
#
#   make            build build/shipbill
#   make test       build and run the unit tests
#   make run        build and start the interactive program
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
FRONTEND_SRC := $(wildcard frontend/src/*.c)
TEST_SRC     := $(wildcard tests/*.c)

BACKEND_OBJ  := $(patsubst %.c,$(BUILD)/%.o,$(BACKEND_SRC))
FRONTEND_OBJ := $(patsubst %.c,$(BUILD)/%.o,$(FRONTEND_SRC))
TEST_OBJ     := $(patsubst %.c,$(BUILD)/%.o,$(TEST_SRC))

LIB   := $(BUILD)/libshipbill.a
APP   := $(BUILD)/shipbill$(EXE)
TESTS := $(BUILD)/shipbill_tests$(EXE)

# The frontend and the tests may only use the backend's public headers; the frontend's own headers stay private.
$(BUILD)/backend/%.o:  CPPFLAGS += -Ibackend/include
$(BUILD)/frontend/%.o: CPPFLAGS += -Ibackend/include -Ifrontend/src
$(BUILD)/tests/%.o:    CPPFLAGS += -Ibackend/include

.PHONY: all test run clean

all: $(APP)

$(LIB): $(BACKEND_OBJ)
	$(AR) rcs $@ $^

$(APP): $(FRONTEND_OBJ) $(LIB)
	$(CC) $(CFLAGS) -o $@ $(FRONTEND_OBJ) $(LIB)

$(TESTS): $(TEST_OBJ) $(LIB)
	$(CC) $(CFLAGS) -o $@ $(TEST_OBJ) $(LIB)

# -MMD -MP writes a .d file next to each object, so editing a header rebuilds what includes it.
$(BUILD)/%.o: %.c
	@$(call MKDIR,$(dir $@))
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

test: $(TESTS)
	$(TESTS)

run: $(APP)
	$(APP)

clean:
	@$(call RMDIR,$(BUILD))

-include $(BACKEND_OBJ:.o=.d) $(FRONTEND_OBJ:.o=.d) $(TEST_OBJ:.o=.d)
