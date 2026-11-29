#ifndef STATION_Q_H
#define STATION_Q_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationQ[] = {
    { 23, "QBRQPKQPWQRBQRPQUIQYD" }
};

static const size_t stationQ_count = sizeof(stationQ) / sizeof(stationQ[0]);

#endif // STATION_Q_H
