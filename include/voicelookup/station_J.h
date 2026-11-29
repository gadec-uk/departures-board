#ifndef STATION_J_H
#define STATION_J_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationJ[] = {
    { 16, "JCHJEQJHNJOHJOR" }
};

static const size_t stationJ_count = sizeof(stationJ) / sizeof(stationJ[0]);

#endif // STATION_J_H
