CC = gcc-11
CFLAGS_BASE = -Wall -Wextra -m64 -std=c11 -pthread -MMD -D_POSIX_C_SOURCE=200809L
CFLAGS =

TARGET = halo
SRCDIR = src
CMDDIR = cmd
INCDIR = include
VENDORDIR = vendor
OBJDIR = obj
BINDIR = bin

CFLAGS_BASE += -I$(INCDIR) -I$(VENDORDIR)/murmurhash -I$(VENDORDIR)/unity

# --- Files discovery
MAIN_SRC = $(wildcard $(CMDDIR)/*.c)
LIB_SRCS = $(wildcard $(SRCDIR)/*.c)
VENDOR_MURMUR_SRCS = $(wildcard $(VENDORDIR)/murmurhash/*.c)
VENDOR_UNITY_SRCS = $(wildcard $(VENDORDIR)/unity/*.c)
TEST_SRCS = $(wildcard test/*.c)

# --- Object and deps generation
MAIN_OBJ = $(patsubst $(CMDDIR)/%.c, $(OBJDIR)/%.o, $(MAIN_SRC))
LIB_OBJS = $(patsubst $(SRCDIR)/%.c, $(OBJDIR)/%.o, $(LIB_SRCS))
VENDOR_MURMUR_OBJS = $(patsubst $(VENDORDIR)/murmurhash/%.c, $(OBJDIR)/%.o, $(VENDOR_MURMUR_SRCS))
VENDOR_UNITY_OBJS = $(patsubst $(VENDORDIR)/unity/%.c, $(OBJDIR)/%.o, $(VENDOR_UNITY_SRCS))
TEST_OBJS = $(patsubst test/%.c, $(OBJDIR)/%.o, $(TEST_SRCS))

ALL_OBJS = $(MAIN_OBJ) $(LIB_OBJS) $(VENDOR_MURMUR_OBJS) $(VENDOR_UNITY_OBJS) $(TEST_OBJS)
DEPS = $(ALL_OBJS:%.o=%.d)

# --- Linker lists
APP_LINK_OBJS = $(MAIN_OBJ) $(LIB_OBJS) $(VENDOR_MURMUR_OBJS)
TEST_LINK_OBJS = $(LIB_OBJS) $(VENDOR_MURMUR_OBJS) $(VENDOR_UNITY_OBJS) $(TEST_OBJS)

# --- Build rules ---
# Build halo
all: release

debug: CFLAGS = $(CFLAGS_BASE) -g -O0
debug: $(BINDIR)/$(TARGET)

release: CFLAGS = $(CFLAGS_BASE) -O3 -DNDEBUG
release: clean $(BINDIR)/$(TARGET)

# Link halo
$(BINDIR)/$(TARGET): $(APP_LINK_OBJS)
	@mkdir -p $(BINDIR)
	@echo "Linking main application: $@"
	$(CC) $(CFLAGS) -o $@ $^

# Test build and run
TEST_TARGET = $(BINDIR)/test_runner

build-test: CFLAGS = $(CFLAGS_BASE) -g -O0
build-test: $(TEST_TARGET)

test: build-test
	@echo "--- Running tests ---"
	./$(TEST_TARGET)
	@echo "--- Tests done ---"

$(TEST_TARGET): $(TEST_LINK_OBJS)
	@mkdir -p $(BINDIR)
	@echo "Linking test runner: $@"
	$(CC) $(CFLAGS) -o $@ $^
	@echo "\n--- Test build successful"

# --- Compilation rules ---
$(OBJDIR)/%.o: $(CMDDIR)/%.c
	@mkdir -p $(OBJDIR)
	@echo "Compiling $< -> $@"
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJDIR)/%.o: $(SRCDIR)/%.c
	@mkdir -p $(OBJDIR)
	@echo "Compiling $< -> $@"
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJDIR)/%.o: $(VENDORDIR)/murmurhash/%.c
	@mkdir -p $(OBJDIR)
	@echo "Compiling $< -> $@"
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJDIR)/%.o: $(VENDORDIR)/unity/%.c
	@mkdir -p $(OBJDIR)
	@echo "Compiling $< -> $@"
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJDIR)/%.o: test/%.c
	@mkdir -p $(OBJDIR)
	@echo "Compiling $< -> $@"
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	@echo "Cleaning up..."
	rm -rf $(OBJDIR) $(BINDIR)

.PHONY: all clean test build-test debug release

-include $(DEPS)