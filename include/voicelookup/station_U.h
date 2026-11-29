#ifndef STATION_U_H
#define STATION_U_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationU[] = {
    { 28, "UCKUDDUHAUHLULCULLULVUMBUNIUPHUPLUPMUPTUPWURMUTTUTYUWL" }
};

static const size_t stationU_count = sizeof(stationU) / sizeof(stationU[0]);

#endif // STATION_U_H
