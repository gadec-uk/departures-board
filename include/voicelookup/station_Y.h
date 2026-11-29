#ifndef STATION_Y_H
#define STATION_Y_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationY[] = {
    { 32, "YAEYALYATYEOYETYNWYOKYRDYRKYRMYRTYSMYSRYVJYVP" }
};

static const size_t stationY_count = sizeof(stationY) / sizeof(stationY[0]);

#endif // STATION_Y_H
