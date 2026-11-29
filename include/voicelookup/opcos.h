#ifndef OPCOS_H
#define OPCOS_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk opcos_codes[] = {
    { 3, "AWCCCHCSEMESGCGNGRGWGXHTHXILLDLELMLOMENTSESNSRSWTLTPVTXCXR" }
};

static const size_t opcos_codes_count = sizeof(opcos_codes) / sizeof(opcos_codes[0]);

#endif // OPCOS_H