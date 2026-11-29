#ifndef STATION_O_H
#define STATION_O_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationO[] = {
    { 21, "OBNOCKOHLOKEOKLOKMOKNOLDOLFOLTOLYOMSOPKOREORNORPORROTFOUNOUSOUTOVEOVROXFOXNOXPOXSOXT" }
};

static const size_t stationO_count = sizeof(stationO) / sizeof(stationO[0]);

#endif // STATION_O_H
