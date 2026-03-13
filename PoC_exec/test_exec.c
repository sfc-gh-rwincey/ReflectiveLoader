//
//  test_exec.c
//
//  Simple test executable for in-memory Mach-O executable loading.
//  Compile with:
//    clang -o test_exec test_exec.c -Wl,-no_fixup_chains -mmacosx-version-min=11.0
//
//  This produces a standard MH_EXECUTE Mach-O binary that can be loaded
//  into memory and executed via the reflective executable loader.
//

#include <stdio.h>
#include <string.h>
#include <unistd.h>

int main(int argc, const char *argv[]) {
    printf("[In-Memory Exec] Hello from a reflectively loaded executable!\n");
    printf("[In-Memory Exec] PID: %d\n", getpid());
    printf("[In-Memory Exec] argc: %d\n", argc);

    for (int i = 0; i < argc; i++) {
        printf("[In-Memory Exec] argv[%d]: %s\n", i, argv[i]);
    }

    // Print something to stderr to test stderr capture
    fprintf(stderr, "[In-Memory Exec] This goes to stderr\n");

    printf("[In-Memory Exec] Done.\n");
    return 42;  // distinctive exit code for verification
}
