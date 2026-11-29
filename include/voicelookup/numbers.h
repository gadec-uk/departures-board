#ifndef SHORT_CODES_H
#define SHORT_CODES_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk short_codes[] = {
    { 2, "0  00 01 02 03 04 05 06 07 08 09 0A 0B 0C 0D 1  10 10A10B10F10R11 11A11B11C11D11F11R12 12A12B12C12D12F12R13 13A13B13F13R14 14A14B14F14R15 15A15B15F15R16 16A16B16F17 17A17B17F18 18F19 19F1A 1B 1C 1D 1F 1R 2  20 21 22 23 24 25 26 27 28 29 2A 2B 2C 2D 2F 2R 3  30 31 32 33 34 35 36 37 38 39 3A 3B 3C 3D 3F 3R 3T 4  40 41 42 43 44 45 46 47 48 49 4A 4B 4C 4D 4E 4F 4R 4T 4W 5  50 51 52 53 54 55 56 57 58 59 5A 5B 5C 5D 5F 5R 6  60 6A 6B 6C 6D 6F 6N 6R 6S 7  70 7A 7B 7C 7D 7F 7N 7R 7S 8  80 8A 8B 8C 8D 8E 8F 8R 8W 9  90 9A 9B 9C 9D 9E 9F 9R 9W A  B  C  D  ZO " }
};

static const size_t short_codes_count = sizeof(short_codes) / sizeof(short_codes[0]);

#endif // SHORT_CODES_H
