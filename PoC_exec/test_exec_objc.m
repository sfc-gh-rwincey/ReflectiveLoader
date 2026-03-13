//
//  test_exec_objc.m
//
//  Test executable with ObjC usage for in-memory loading.
//  Compile with:
//    clang -o test_exec_objc test_exec_objc.m -framework Foundation \
//          -Wl,-no_fixup_chains -mmacosx-version-min=11.0
//

#import <Foundation/Foundation.h>
#import <stdio.h>

int main(int argc, const char *argv[]) {
  @autoreleasepool {
    printf("[In-Memory ObjC Exec] Hello from reflectively loaded ObjC "
           "executable!\n");
    printf("[In-Memory ObjC Exec] PID: %d\n", getpid());

    NSProcessInfo *info = [NSProcessInfo processInfo];
    printf("[In-Memory ObjC Exec] Host: %s\n", [[info hostName] UTF8String]);
    printf("[In-Memory ObjC Exec] OS Version: %s\n",
           [[info operatingSystemVersionString] UTF8String]);

    NSString *greeting =
        [NSString stringWithFormat:@"Loaded at %@", [NSDate date]];
    printf("[In-Memory ObjC Exec] %s\n", [greeting UTF8String]);

    printf("[In-Memory ObjC Exec] Done.\n");
  }
  return 0;
}
