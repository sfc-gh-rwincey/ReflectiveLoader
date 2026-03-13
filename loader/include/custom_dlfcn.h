/*
 * Licensed to the Apache Software Foundation (ASF) under one
 * or more contributor license agreements.  See the NOTICE file
 * distributed with this work for additional information
 * regarding copyright ownership.  The ASF licenses this file
 * to you under the Apache License, Version 2.0 (the
 * "License"); you may not use this file except in compliance
 * with the License.  You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY
 * KIND, either express or implied.  See the License for the
 * specific language governing permissions and limitations
 * under the License.
 */

#ifndef __CUSTOM_DLFCN__
#define __CUSTOM_DLFCN__

#include <dlfcn.h>

#ifdef __cplusplus
extern "C" {
#endif

extern int custom_dlclose(void* __handle);
extern char* custom_dlerror(void);
extern void* custom_dlopen(const char* __path, int __mode);
extern void* custom_dlsym(void* __handle, const char* __symbol);
extern void* custom_dlopen_from_memory(void* mh, int len);

/* Load a Mach-O executable (MH_EXECUTE) from memory.
 * Returns an opaque handle, or NULL on error.
 * The image is loaded, linked, ObjC-registered, and initializers are run.
 * Use custom_dlget_entry() to retrieve the entry point. */
extern void* custom_dlopen_executable_from_memory(void* mh, int len);

/* Get the entry point of a loaded executable image.
 * Tries LC_MAIN first, then falls back to LC_UNIXTHREAD.
 * Returns function pointer, or NULL on error. */
extern void* custom_dlget_entry(void* __handle);

#ifdef __cplusplus
}
#endif

#endif // __CUSTOM_DLFCN__
