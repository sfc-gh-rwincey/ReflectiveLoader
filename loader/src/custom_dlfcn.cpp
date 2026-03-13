/* -*- mode: C++; c-basic-offset: 4; tab-width: 4 -*-
 *
 * Copyright (c) 2004-2010 Apple Inc. All rights reserved.
 *
 * @APPLE_LICENSE_HEADER_START@
 *
 * This file contains Original Code and/or Modifications of Original Code
 * as defined in and that are subject to the Apple Public Source License
 * Version 2.0 (the 'License'). You may not use this file except in
 * compliance with the License. Please obtain a copy of the License at
 * http://www.opensource.apple.com/apsl/ and read it before using this
 * file.
 *
 * The Original Code and all software distributed under the License are
 * distributed on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER
 * EXPRESS OR IMPLIED, AND APPLE HEREBY DISCLAIMS ALL SUCH WARRANTIES,
 * INCLUDING WITHOUT LIMITATION, ANY WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE, QUIET ENJOYMENT OR NON-INFRINGEMENT.
 * Please see the License for the specific language governing rights and
 * limitations under the License.
 *
 * @APPLE_LICENSE_HEADER_END@
 */

#include <custom_dlfcn.h>
#include <fstream>
#include <sys/mman.h>
#include <mach/mach.h>
#include <libkern/OSCacheControl.h>

#include "ImageLoaderMachO.h"

#include "mach-o/dyld.h"

#import <mach-o/fat.h>
#import <mach-o/arch.h>
#import <mach-o/swap.h>
#import <mach-o/loader.h>

// ObjC Runtime integration
#include "ObjCRuntime.h"
#include <vector>
#include <string>

namespace isolator
{

  // actual definition for opaque type
  struct __NSObjectFileImage
  {
    ImageLoader *image;
    const void *imageBaseAddress; // not used with OFI created from files
    size_t imageLength;           // not used with OFI created from files
  };
  typedef __NSObjectFileImage *NSObjectFileImage;

  static NSModule _dyld_link_module(NSObjectFileImage object_addr, size_t object_size, const char *moduleName, uint32_t options);

  extern ImageLoader::LinkContext g_linkContext;

  thread_local char *_err_buf = nullptr;
  thread_local size_t _err_buf_size = 0;

  void clean_error()
  {
    if (_err_buf)
      _err_buf[0] = 0;
  }

  void set_dlerror(const std::string &msg)
  {
    if (msg.size() >= _err_buf_size)
    {
      if (_err_buf)
        free(_err_buf);

      _err_buf = static_cast<char *>(malloc(msg.size() + 1));
      _err_buf_size = msg.size() + 1;
    }
    strcpy(_err_buf, msg.c_str());
  }

  static bool is_absolute_path(const char *path)
  {
    return path && path[0] == '/';
  }

  std::string base_name(const std::string &path)
  {
    return path.substr(path.find_last_of("/\\") + 1);
  }

  void *with_limitation(std::string msg)
  {
    static std::string disclaimer = "\n"
                                    "DISCLAIMER: You are using non system mach-o dynamic loader. "
                                    "Avoid to using it in production code.\n";
    set_dlerror("Limitation: " + msg + disclaimer);
    return nullptr;
  }

  void *with_error(std::string msg)
  {
    set_dlerror(msg);
    return nullptr;
  }

  // ObjectSectionEntry structure to match ObjCEnabledMemoryManager
  struct ObjectSectionEntry
  {
    uint8_t *pointer;
    uintptr_t size;
    std::string section;

    ObjectSectionEntry(uint8_t *pointer,
                       uintptr_t size,
                       const std::string &section)
        : pointer(pointer), size(size), section(section) {}
  };

  void registerObjC(ImageLoaderMachO *image)
  {
    printf("dyld: registerObjC() starting\n");

    // Create ObjC runtime instance
    mull::objc::Runtime runtime;

    // List of ObjC sections we need to process
    std::vector<ObjectSectionEntry> objcSections;

    // Define the ObjC sections we need to extract
    const char *objcSectionNames[] = {
        "__objc_selrefs",
        "__objc_classlist",
        "__objc_classrefs",
        "__objc_superrefs",
        "__objc_catlist"};

    // Extract ObjC sections from the ImageLoaderMachO
    for (const char *sectionName : objcSectionNames)
    {
      void *sectionStart = nullptr;
      size_t sectionSize = 0;

      // Get section content using ImageLoaderMachO's getSectionContent method
      if (image->getSectionContent("__DATA", sectionName, &sectionStart, &sectionSize))
      {
        // printf("dyld: Found ObjC section %s at %p, size: %zu\n", sectionName, sectionStart, sectionSize);

        ObjectSectionEntry entry(static_cast<uint8_t *>(sectionStart),
                                 sectionSize,
                                 std::string(sectionName));
        objcSections.push_back(entry);
      }
      else
      {
        // Try __DATA_CONST segment as well (used in newer binaries)
        if (image->getSectionContent("__DATA_CONST", sectionName, &sectionStart, &sectionSize))
        {
          // printf("dyld: Found ObjC section %s in __DATA_CONST at %p, size: %zu\n", sectionName, sectionStart, sectionSize);

          ObjectSectionEntry entry(static_cast<uint8_t *>(sectionStart),
                                   sectionSize,
                                   std::string(sectionName));
          objcSections.push_back(entry);
        }
      }
    }

    if (objcSections.empty())
    {
      printf("dyld: No ObjC sections found in image\n");
      return;
    }

    int numRegisteredClasses = objc_getClassList(NULL, 0);
    // printf("dyld: ObjC classes before registration: %d\n", numRegisteredClasses);

    // Register selectors first
    for (ObjectSectionEntry &entry : objcSections)
    {
      if (entry.section.find("__objc_selrefs") != std::string::npos)
      {
        // printf("dyld: Registering selectors from %s\n", entry.section.c_str());
        runtime.registerSelectors(entry.pointer, entry.size);
      }
    }

    // Add classes from class list
    for (ObjectSectionEntry &entry : objcSections)
    {
      if (entry.section.find("__objc_classlist") != std::string::npos)
      {
        // printf("dyld: Adding classes from %s\n", entry.section.c_str());
        runtime.addClassesFromSection(entry.pointer, entry.size);
      }
    }

    // Register all classes
    printf("dyld: Registering classes\n");
    runtime.registerClasses();

    // Add class references
    for (ObjectSectionEntry &entry : objcSections)
    {
      if (entry.section.find("__objc_classrefs") != std::string::npos)
      {
        // printf("dyld: Adding class references from %s\n", entry.section.c_str());
        runtime.addClassesFromClassRefsSection(entry.pointer, entry.size);
      }
    }

    // Add superclass references
    for (ObjectSectionEntry &entry : objcSections)
    {
      if (entry.section.find("__objc_superrefs") != std::string::npos)
      {
        // printf("dyld: Adding superclass references from %s\n", entry.section.c_str());
        runtime.addClassesFromSuperclassRefsSection(entry.pointer, entry.size);
      }
    }

    // Add categories
    for (ObjectSectionEntry &entry : objcSections)
    {
      if (entry.section.find("__objc_catlist") != std::string::npos)
      {
        // printf("dyld: Adding categories from %s\n", entry.section.c_str());
        runtime.addCategoriesFromSection(entry.pointer, entry.size);
      }
    }

    printf("dyld: registerObjC() completed\n");
  }

  extern "C" char *custom_dlerror(void)
  {
    if (_err_buf && _err_buf[0] == 0)
      return nullptr;

    return _err_buf;
  }

  extern "C" void *custom_dlopen(const char *__path, int __mode)
  {
    try
    {
      clean_error();
      if (!is_absolute_path(__path))
        return with_limitation("Only absolute path is supported. Please specify "
                               "full path to binary.");

      std::fstream lib_f(__path, std::ios::in | std::ios::binary);
      if (!lib_f.is_open())
        return with_error("File does not exist.");

      std::streampos fsize = lib_f.tellg();
      lib_f.seekg(0, std::ios::end);
      fsize = lib_f.tellg() - fsize;
      lib_f.seekg(0, std::ios::beg);

      std::vector<char> buff(fsize);
      lib_f.read(buff.data(), fsize);
      lib_f.close();

      std::string file_name = base_name(__path);
      auto mh = reinterpret_cast<const macho_header *>(buff.data());

      // Load image step
      auto image = ImageLoaderMachO::instantiateFromMemory(file_name.c_str(), mh, fsize, g_linkContext);

      bool forceLazysBound = true;
      bool preflightOnly = false;
      bool neverUnload = false;

      // Link step
      std::vector<const char *> rpaths;
      ImageLoader::RPathChain loaderRPaths(NULL, &rpaths);
      image->link(g_linkContext, forceLazysBound, preflightOnly, neverUnload, loaderRPaths, __path);

      // Initialization of static objects step
      ImageLoader::InitializerTimingList initializerTimes[1];
      initializerTimes[0].count = 0;
      image->runInitializers(g_linkContext, initializerTimes[0]);

      return image;
    }
    catch (const char *msg)
    {
      printf("custom_dlopen: error %s\n", msg);

      return with_error("Error happens during dlopen execution. " + std::string(msg));
    }
    catch (...)
    {
      printf("custom_dlopen: error ??\n");

      return with_error("Error happens during dlopen execution. Unknown reason...");
    }
  }

  extern "C" void *custom_dlopen_from_memory(void *mh, int len)
  {
    try
    {
      const char *path = "foobar";

      // Load image step
      auto image = ImageLoaderMachO::instantiateFromMemory(path, (macho_header *)mh, len, g_linkContext);

      printf("dyld: 'ImageLoaderMachO::instantiateFromMemory' completed (image addr: %p)\n", image);

      bool forceLazysBound = true;
      bool preflightOnly = false;
      bool neverUnload = false;

      // Link step
      std::vector<const char *> rpaths;
      ImageLoader::RPathChain loaderRPaths(NULL, &rpaths);
      image->link(g_linkContext, forceLazysBound, preflightOnly, neverUnload, loaderRPaths, path);

      printf("dyld: 'image->link' completed\n");

      // Register ObjC classes step
      registerObjC(static_cast<ImageLoaderMachO *>(image));

      // Initialization of static objects step
      ImageLoader::InitializerTimingList initializerTimes[1];
      initializerTimes[0].count = 0;
      image->runInitializers(g_linkContext, initializerTimes[0]);

      printf("dyld: 'image->runInitializers' completed\n");

      return image;
    }
    catch (const char *msg)
    {
      printf("custom_dlopen_from_memory: error %s\n", msg);

      return with_error("Error happens during custom_dlopen_from_memory execution. " + std::string(msg));
    }
    catch (...)
    {
      printf("custom_dlopen_from_memory: error ??\n");

      return with_error("Error happens during custom_dlopen_from_memory execution. Unknown reason...");
    }
  }

  extern "C" void *custom_dlsym(void *__handle, const char *__symbol)
  {
    try
    {
      clean_error();

      std::string underscoredName = "_" + std::string(__symbol);
      const ImageLoader *image = reinterpret_cast<ImageLoader *>(__handle);

      auto sym = image->findExportedSymbol(underscoredName.c_str(), true, &image);
      if (sym != NULL)
      {
        auto addr = image->getExportedSymbolAddress(sym, g_linkContext, nullptr, false,
                                                    underscoredName.c_str());
        return reinterpret_cast<void *>(addr);
      }
      return with_error("Symbol " + std::string(__symbol) + " is not found.");
    }
    catch (const char *msg)
    {
      return with_error("Error happens during dlsym execution. " + std::string(msg));
    }
    catch (...)
    {
      return with_error("Error happens during dlsym execution. Unknown reason...");
    }
  }

  // ============================================================
  // PAC (Pointer Authentication) instruction stripping for arm64e
  //
  // When loading arm64e binaries into an arm64 process, PAC instructions
  // must be neutralized. We replace:
  //   - PACIASP/PACIBSP/AUTIASP/AUTIBSP etc. -> NOP
  //   - RETAA/RETAB -> RET
  //   - BRAAZ/BRABZ/BLRAAZ/BLRABZ Xn -> BR/BLR Xn
  //   - BRAA/BRAB/BLRAA/BLRAB Xn,Xm -> BR/BLR Xn
  //   - PACIA/PACIB/AUTIA/AUTIB/... Xd,Xn -> NOP
  //   - XPACI/XPACD Xd -> NOP
  // ============================================================

  #define ARM64_NOP  0xD503201F
  #define ARM64_RET  0xD65F03C0

  static bool is_arm64e_binary(const struct mach_header *mh)
  {
    if (mh->magic != MH_MAGIC_64)
      return false;
    // arm64e uses CPU_TYPE_ARM64 with CPU_SUBTYPE_ARM64E
    return (mh->cputype == CPU_TYPE_ARM64 &&
            (mh->cpusubtype & ~CPU_SUBTYPE_MASK) == CPU_SUBTYPE_ARM64E);
  }

  static unsigned int strip_pac_instructions(uint32_t *code, size_t code_size)
  {
    unsigned int count = 0;
    size_t num_insns = code_size / sizeof(uint32_t);

    for (size_t i = 0; i < num_insns; i++) {
      uint32_t insn = code[i];
      uint32_t replacement = 0;
      bool patch = false;

      // --- Group 1: HINT-space PAC instructions (exact match) ---
      // These are all in the HINT encoding space (0xD503_2xxx)
      switch (insn) {
        case 0xD503233F: // PACIASP
        case 0xD503237F: // PACIBSP
        case 0xD50323BF: // AUTIASP
        case 0xD50323FF: // AUTIBSP
        case 0xD503231F: // PACIAZ
        case 0xD503235F: // PACIBZ
        case 0xD503239F: // AUTIAZ
        case 0xD50323DF: // AUTIBZ
        case 0xD503211F: // PACIA1716
        case 0xD503215F: // PACIB1716
        case 0xD503219F: // AUTIA1716
        case 0xD50321DF: // AUTIB1716
        case 0xD50320FF: // XPACLRI
          replacement = ARM64_NOP;
          patch = true;
          break;

        // --- Group 2: Authenticated returns ---
        case 0xD65F0BFF: // RETAA
        case 0xD65F0FFF: // RETAB
          replacement = ARM64_RET;
          patch = true;
          break;

        default:
          break;
      }

      if (!patch) {
        // --- Group 3: Authenticated branches (Z variants, no modifier) ---
        // BRAAZ Xn:  1101_0110_0001_1111_0000_10nn_nnn1_1111
        // BRABZ Xn:  1101_0110_0001_1111_0000_11nn_nnn1_1111
        // BLRAAZ Xn: 1101_0110_0011_1111_0000_10nn_nnn1_1111
        // BLRABZ Xn: 1101_0110_0011_1111_0000_11nn_nnn1_1111
        // Mask: preserve bit24=0, ignore bit21(BL), ignore bit10(A/B), require Rm=11111
        if ((insn & 0xFFBFF81F) == 0xD61F081F) {
          uint32_t rn = (insn >> 5) & 0x1F;
          bool is_link = (insn & 0x00200000) != 0; // bit 21 distinguishes BR vs BLR
          if (is_link)
            replacement = 0xD63F0000 | (rn << 5); // BLR Xn
          else
            replacement = 0xD61F0000 | (rn << 5); // BR Xn
          patch = true;
        }

        // --- Group 4: Authenticated branches (with modifier Xm) ---
        // BRAA Xn,Xm:  1101_0111_0001_1111_0000_10nn_nnnm_mmmm
        // BRAB Xn,Xm:  1101_0111_0001_1111_0000_11nn_nnnm_mmmm
        // BLRAA Xn,Xm: 1101_0111_0011_1111_0000_10nn_nnnm_mmmm
        // BLRAB Xn,Xm: 1101_0111_0011_1111_0000_11nn_nnnm_mmmm
        // Mask: preserve bit24=1, ignore bit21(BL), ignore bit10(A/B), ignore Rn/Rm
        else if ((insn & 0xFFBFF800) == 0xD71F0800) {
          uint32_t rn = (insn >> 5) & 0x1F;
          bool is_link = (insn & 0x00200000) != 0; // bit 21 distinguishes BR vs BLR
          if (is_link)
            replacement = 0xD63F0000 | (rn << 5); // BLR Xn
          else
            replacement = 0xD61F0000 | (rn << 5); // BR Xn
          patch = true;
        }

        // --- Group 5: Register PAC instructions ---
        // PACIA/PACIB/PACDA/PACDB Xd,Xn and AUTIA/AUTIB/AUTDA/AUTDB Xd,Xn
        // All: 1101_1010_1100_0001_00xx_xxnn_nnnd_dddd = 0xDAC10{op}{Rn}{Rd}
        // op bits [12:10] select the variant
        else if ((insn & 0xFFFF0000) == 0xDAC10000 && (insn & 0x0000C000) == 0x00000000) {
          replacement = ARM64_NOP;
          patch = true;
        }

        // PACIZA/PACIZB/PACDZA/PACDZB/AUTIZA/AUTIZB/AUTDZA/AUTDZB Xd
        // All: 1101_1010_1100_0001_001x_xx11_111d_dddd = 0xDAC12{op}E{Rd}
        else if ((insn & 0xFFFF0000) == 0xDAC10000 && (insn & 0x0000C000) == 0x00004000) {
          replacement = ARM64_NOP;
          patch = true;
        }

        // XPACI Xd: 1101_1010_1100_0001_0100_0011_111d_dddd = 0xDAC143E{Rd}
        // XPACD Xd: 1101_1010_1100_0001_0100_0111_111d_dddd = 0xDAC147E{Rd}
        else if ((insn & 0xFFFFFFE0) == 0xDAC143E0 || (insn & 0xFFFFFFE0) == 0xDAC147E0) {
          replacement = ARM64_NOP;
          patch = true;
        }
      }

      if (patch) {
        code[i] = replacement;
        count++;
      }
    }

    return count;
  }

  static void strip_pac_from_image(ImageLoaderMachO *image)
  {
    if (!is_arm64e_binary(image->machHeader()))
      return;

    unsigned int total_patched = 0;

    for (unsigned int seg = 0; seg < image->segmentCount(); seg++) {
      // Only patch executable segments (__TEXT)
      if (!image->segExecutable(seg))
        continue;

      // Skip __PAGEZERO
      const char *name = image->segName(seg);
      if (strcmp(name, "__PAGEZERO") == 0)
        continue;

      uintptr_t seg_addr = image->segActualLoadAddress(seg);
      uintptr_t seg_size = image->segSize(seg);

      if (seg_addr == 0 || seg_size == 0)
        continue;

      // Make segment writable for patching (W^X: can't have RWX simultaneously)
      kern_return_t kr = vm_protect(mach_task_self(), seg_addr, seg_size, false,
                                    VM_PROT_READ | VM_PROT_WRITE);
      if (kr != KERN_SUCCESS) {
        printf("pac_strip: vm_protect RW failed for segment %s (addr=%p, size=0x%lx, kr=%d)\n",
               name, (void*)seg_addr, seg_size, kr);
        continue;
      }

      unsigned int patched = strip_pac_instructions((uint32_t *)seg_addr, seg_size);
      total_patched += patched;

      // Restore executable protection (R-X)
      vm_protect(mach_task_self(), seg_addr, seg_size, false,
                 VM_PROT_READ | VM_PROT_EXECUTE);

      // Flush instruction cache after patching code
      sys_icache_invalidate((void*)seg_addr, seg_size);
    }

    if (total_patched > 0) {
      printf("pac_strip: patched %u PAC instructions in arm64e binary\n", total_patched);
    }
  }

  extern "C" void *custom_dlopen_executable_from_memory(void *mh, int len)
  {
    try
    {
      const char *path = "in-memory-exec";

      // Load executable image — same pipeline as dylib but MH_EXECUTE is now allowed
      auto image = ImageLoaderMachO::instantiateFromMemory(path, (macho_header *)mh, len, g_linkContext);

      // Strip PAC instructions from arm64e binaries before linking/execution
      strip_pac_from_image(static_cast<ImageLoaderMachO *>(image));

      bool forceLazysBound = true;
      bool preflightOnly = false;
      bool neverUnload = false;

      // Link step — resolves imported symbols via flat binding
      std::vector<const char *> rpaths;
      ImageLoader::RPathChain loaderRPaths(NULL, &rpaths);
      image->link(g_linkContext, forceLazysBound, preflightOnly, neverUnload, loaderRPaths, path);

      // Register ObjC classes if present
      registerObjC(static_cast<ImageLoaderMachO *>(image));

      // Run initializers (__mod_init_func / static constructors)
      ImageLoader::InitializerTimingList initializerTimes[1];
      initializerTimes[0].count = 0;
      image->runInitializers(g_linkContext, initializerTimes[0]);

      return image;
    }
    catch (const char *msg)
    {
      return with_error("Error during executable load: " + std::string(msg));
    }
    catch (...)
    {
      return with_error("Error during executable load: unknown reason");
    }
  }

  extern "C" void *custom_dlget_entry(void *__handle)
  {
    try
    {
      clean_error();
      if (__handle == nullptr)
      {
        set_dlerror("custom_dlget_entry: NULL handle");
        return nullptr;
      }

      ImageLoaderMachO *image = static_cast<ImageLoaderMachO *>(
          reinterpret_cast<ImageLoader *>(__handle));

      // Try LC_MAIN first (modern binaries)
      void *entry = image->getEntryFromLC_MAIN();
      if (entry != nullptr)
        return entry;

      // Fall back to LC_UNIXTHREAD (legacy binaries)
      entry = image->getEntryFromLC_UNIXTHREAD();
      return entry;
    }
    catch (const char *msg)
    {
      set_dlerror(std::string("custom_dlget_entry: ") + msg);
      return nullptr;
    }
    catch (...)
    {
      set_dlerror("custom_dlget_entry: unknown error");
      return nullptr;
    }
  }

  extern "C" int custom_dlclose(void *__handle)
  {
    if (__handle == nullptr)
    {
      set_dlerror("Error happens during dlclose execution. Handle does not refer "
                  "to an open object.");
      return -1;
    }
    ImageLoader *image = reinterpret_cast<ImageLoader *>(__handle);
    ImageLoader::deleteImage(image);
    return 0;
  }

} // namespace isolator
