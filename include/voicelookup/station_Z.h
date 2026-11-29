#ifndef STATION_Z_H
#define STATION_Z_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationZ[] = {
    { 33, "ZCWZFDZLW" }
};

static const size_t stationZ_count = sizeof(stationZ) / sizeof(stationZ[0]);

#endif // STATION_Z_H
