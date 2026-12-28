#include <stdint.h>
#include <stddef.h>

#include "../include/kernel.h"

void create_dirs() {
#ifndef __DISABLE_DEFAULT_FS_PATHS__
   const char *dirs[] = {
      "/private", "/kernel", "/hw", "/mod", "/sw", "/etc",
      "/ram", "/antartica", "/su", "/bin", "/proc", "/sbin",
      "/config", "/res", "/boot", "/boot/logs", "/data", "/secure", "/neo"
   };
   size_t count = sizeof(dirs) / sizeof(dirs[0]);
   for (size_t i = 0; i < count; i++) {
      kmkdir(dirs[i]);
   }// for
#endif
}// create_dirs

void create_slot_dirs() {
   kmkdir("/slot/a");
   kmkdir("/slot/b");
}// create_slot_dirs
