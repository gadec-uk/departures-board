#ifndef STATION_I_H
#define STATION_I_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationI[] = {
    { 15, "IFDIFIIGDILKILNIMWINCINEINGINHINKINPINRINSINTINVIPSIRLIRVISLISPIVAIVRIVY" }
};

static const size_t stationI_count = sizeof(stationI) / sizeof(stationI[0]);

#endif // STATION_I_H
