#ifndef STATION_X_H
#define STATION_X_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationX[] = {
    { 31, "XFGXFIXGTXLBXPBXQBXTHXXT" }
};

static const size_t stationX_count = sizeof(stationX) / sizeof(stationX[0]);

#endif // STATION_X_H
