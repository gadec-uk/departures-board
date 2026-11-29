#ifndef STATION_V_H
#define STATION_V_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationV[] = {
    { 29, "VALVICVIRVXH" }
};

static const size_t stationV_count = sizeof(stationV) / sizeof(stationV[0]);

#endif // STATION_V_H
