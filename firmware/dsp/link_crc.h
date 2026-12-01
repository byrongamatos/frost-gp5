#ifndef FROST_LINK_CRC_H
#define FROST_LINK_CRC_H
#include <stdint.h>
#include "engine/hot_code.h"
/* Link frame CRC-8 (polynomial 0x07, MSB first, initial 0), two nibble lookups per byte.
 * Same value as the bit-at-a-time loop it replaces (A6: that loop was ~3.7k instructions
 * for a 48-byte reply, most of a slot edit's main-loop cost). 16 bytes of RAM data. */
static uint8_t frost_crc8_nibble[16]={0x00,0x07,0x0e,0x09,0x1c,0x1b,0x12,0x15,0x38,0x3f,0x36,0x31,0x24,0x23,0x2a,0x2d};
static inline FROST_CTL_INLINE uint8_t frost_crc8_byte(uint8_t crc,uint8_t byte)
{
    unsigned c=(unsigned)(crc^byte);
    c=((c<<4)&255u)^frost_crc8_nibble[c>>4];
    return (uint8_t)(((c<<4)&255u)^frost_crc8_nibble[c>>4]);
}
#endif
