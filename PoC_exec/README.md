# PoC_exec — In-Memory Mach-O Executable Loader

Proof of concept for loading and executing Mach-O executables (MH_EXECUTE) entirely from memory, analogous to what ulexecve does for ELF binaries on Linux.

This extends the existing ReflectiveLoader (which handles dylibs/bundles) to also support standalone executables.

## How it works

1. The payload (a Mach-O executable) is read into memory from a file or URL
2. Fat/universal binaries are handled — the native architecture slice is extracted
3. The executable is loaded via `custom_dlopen_executable_from_memory()` which:
   - Parses the Mach-O headers and load commands
   - Maps segments into memory (skipping `__PAGEZERO`)
   - Processes `LC_DYLD_CHAINED_FIXUPS` if present (modern binaries)
   - Resolves imported symbols via two-level namespace and dependent library resolution
   - Registers ObjC classes/selectors if present
   - Runs static constructors (`__mod_init_func`)
4. The entry point is retrieved via `custom_dlget_entry()` (LC_MAIN or LC_UNIXTHREAD)
5. The executable is called with `main(argc, argv, envp, apple[])` calling convention
6. By default, execution happens in a forked child process with stdout/stderr captured via pipes

## Building

First build the loader library:
```
cd ../loader/build
cmake .. -DCMAKE_OSX_SYSROOT=$(xcrun --show-sdk-path)
make
```

Then build the PoC and test payloads:
```
cd ../PoC_exec
make
```

## Usage

```
# Execute a binary from disk (forked — safe, captures output)
./poc_exec /path/to/binary arg1 arg2

# Execute a Mach-O binary from memory (forked)
./poc_exec ./test_exec arg1 arg2

# Load from URL
./poc_exec http://host/binary

# Execute with in-process mode (direct call — for debugging)
./poc_exec --inprocess ./test_exec hello world

# Load an existing system/Homebrew binary from disk
./poc_exec /opt/homebrew/bin/jq --version
```

Run all tests:
```
make test
```

## Test payloads

- `test_exec.c` — Simple C executable that prints args and returns exit code 42 (compiled without chained fixups)
- `test_exec_objc.m` — ObjC executable that uses Foundation classes (compiled without chained fixups)
- `test_exec_chained` — Same C test compiled with `LC_DYLD_CHAINED_FIXUPS` (modern default)

## Chained Fixups Support

The loader supports both classic (`LC_DYLD_INFO_ONLY`) and modern (`LC_DYLD_CHAINED_FIXUPS`) binding formats:

- **`DYLD_CHAINED_PTR_64_OFFSET`** (format 6) — standard arm64 user binaries, Homebrew installs
- **`DYLD_CHAINED_PTR_64`** (format 2) — standard 64-bit binaries
- **`DYLD_CHAINED_PTR_ARM64E*`** (formats 1, 9, 12) — arm64e pointer format (see limitations)

This means you can load arbitrary arm64 binaries from disk without recompiling them.

## Known Limitations

1. **arm64e system binaries** (`/usr/bin/whoami`, `/bin/ls`, etc.) will crash with SIGBUS. Apple system binaries are compiled for arm64e with pointer authentication (PAC). The authenticated branch instructions (`braa`/`blraa`) expect PAC-signed pointers which our loader cannot provide. This is a hardware-level limitation.

2. **Binaries with private library dependencies** (e.g., cmake with `@rpath` libraries) may fail if their dependent libraries aren't already loaded in the host process or discoverable via standard library paths.

3. PIE executables (default on modern macOS) are fully supported — the loader applies ASLR slide.

4. The entitlements file grants `allow-unsigned-executable-memory` and `disable-executable-page-protection`, required for mapping and executing unsigned code in memory.
