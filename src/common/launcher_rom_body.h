#ifndef RUI_LAUNCHER_ROM_BODY_H
#define RUI_LAUNCHER_ROM_BODY_H
#include <stddef.h>
#include <stdint.h>

/* whole_file: SystemProfile.rom_whole_file. */
static inline size_t launcher_rom_header_bytes(int whole_file,
                                               const uint8_t* bytes,size_t count) {
    /* 3DS cartridges, HOME profile manifests and Wii U programs bind every
     * selected byte. Their size is not a SNES copier-header indication. */
    if(whole_file)return 0;
    if(count>16 && bytes[0]=='N' && bytes[1]=='E' && bytes[2]=='S' && bytes[3]==0x1a)return 16;
    return count%1024==512?512:0;
}
#endif
