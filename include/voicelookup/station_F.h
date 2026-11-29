#ifndef STATION_F_H
#define STATION_F_H

#include <stdint.h>
#include <stddef.h>

#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

static const StationChunk stationF[] = {
    { 12, "FALFAVFAZFBYFCNFEAFELFENFERFFAFFDFGHFGTFGWFILFINFITFKCFKGFKKFKWFLDFLEFLFFLIFLMFLNFLTFLWFLXFMLFMRFMTFNBFNCFNHFNNFNRFNTFNVFNWFNYFOCFODFOGFOHFOKFORFOXFPKFRBFRDFREFRFFRIFRLFRMFRNFROFRSFRTFRWFRYFSBFSGFSKFSTFTMFTNFTWFWYFXNFYSFZHFZPFZW" }
};

static const size_t stationF_count = sizeof(stationF) / sizeof(stationF[0]);

#endif // STATION_F_H
