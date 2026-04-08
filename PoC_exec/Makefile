# Makefile for PoC_exec — In-Memory Mach-O Executable Loader
#
# Prerequisites: build the loader library first:
#   cd ../loader/build && cmake .. -DCMAKE_OSX_SYSROOT=$(xcrun --show-sdk-path) && make
#
# Then:
#   make          — builds everything
#   make test     — builds and runs the test
#   make clean    — removes build artifacts

SDK := $(shell xcrun --show-sdk-path)
CC := clang
CXX := clang++
LOADER_DIR := ../loader
LOADER_LIB := $(LOADER_DIR)/build/libloader.a
LOADER_INC := $(LOADER_DIR)/include

# Minimum deployment target — must match loader build to avoid LC_DYLD_CHAINED_FIXUPS
MIN_MACOS := 11.0

CFLAGS := -mmacosx-version-min=$(MIN_MACOS) -isysroot $(SDK) -Wl,-no_fixup_chains
CXXFLAGS := -std=c++11 -mmacosx-version-min=$(MIN_MACOS) -isysroot $(SDK)
LDFLAGS := -framework Foundation -lc++

.PHONY: all clean test

all: poc_exec test_exec test_exec_objc test_exec_chained

# --- PoC loader binary ---
poc_exec: main.mm $(LOADER_LIB)
	$(CXX) $(CXXFLAGS) -I$(LOADER_INC) -o $@ $< $(LOADER_LIB) $(LDFLAGS) -lobjc
	@echo "[+] Built poc_exec"

# --- Test payload: pure C executable (no chained fixups) ---
test_exec: test_exec.c
	$(CC) $(CFLAGS) -o $@ $<
	@echo "[+] Built test_exec"

# --- Test payload: ObjC executable (no chained fixups) ---
test_exec_objc: test_exec_objc.m
	$(CC) $(CFLAGS) -framework Foundation -o $@ $<
	@echo "[+] Built test_exec_objc"

# --- Test payload: C executable WITH chained fixups (modern default) ---
test_exec_chained: test_exec.c
	$(CC) -arch arm64 -mmacosx-version-min=13.0 -isysroot $(SDK) -o $@ $<
	@echo "[+] Built test_exec_chained (with LC_DYLD_CHAINED_FIXUPS)"

# --- Run the test ---
test: all
	@echo ""
	@echo "=== Testing C executable (forked, no chained fixups) ==="
	./poc_exec ./test_exec arg1 arg2; test $$? -eq 42
	@echo ""
	@echo "=== Testing ObjC executable (forked) ==="
	./poc_exec ./test_exec_objc
	@echo ""
	@echo "=== Testing C executable WITH chained fixups (forked) ==="
	./poc_exec ./test_exec_chained arg1 arg2; test $$? -eq 42
	@echo ""
	@echo "=== Testing system binary: /usr/bin/whoami (forked) ==="
	./poc_exec /usr/bin/whoami
	@echo ""
	@echo "=== Testing arm64e binary: /tmp/whoami_arm64e (forked) ==="
	./poc_exec /tmp/whoami_arm64e || true
	@echo ""
	@echo "=== Testing C executable (in-process) ==="
	./poc_exec --inprocess ./test_exec hello world; test $$? -eq 42

clean:
	rm -f poc_exec test_exec test_exec_objc test_exec_chained
