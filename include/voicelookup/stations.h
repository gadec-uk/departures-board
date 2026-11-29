#ifndef STATIONS_H
#define STATIONS_H

#include <stdint.h>
#include <stddef.h>

// Common struct definition shared by all station headers
#ifndef STATION_CHUNK_DEFINED
#define STATION_CHUNK_DEFINED
typedef struct {
    uint8_t folder;
    const char* code;
} StationChunk;
#endif

#include "station_A.h"
#include "station_B.h"
#include "station_C.h"
#include "station_D.h"
#include "station_E.h"
#include "station_F.h"
#include "station_G.h"
#include "station_H.h"
#include "station_I.h"
#include "station_J.h"
#include "station_K.h"
#include "station_L.h"
#include "station_M.h"
#include "station_N.h"
#include "station_O.h"
#include "station_P.h"
#include "station_Q.h"
#include "station_R.h"
#include "station_S.h"
#include "station_T.h"
#include "station_U.h"
#include "station_V.h"
#include "station_W.h"
#include "station_X.h"
#include "station_Y.h"
#include "station_Z.h"

typedef struct {
    const StationChunk* chunks;
    size_t count;
} LetterIndex;

static const LetterIndex master_station_index[26] = {
    { stationA, stationA_count },
    { stationB, stationB_count },
    { stationC, stationC_count },
    { stationD, stationD_count },
    { stationE, stationE_count },
    { stationF, stationF_count },
    { stationG, stationG_count },
    { stationH, stationH_count },
    { stationI, stationI_count },
    { stationJ, stationJ_count },
    { stationK, stationK_count },
    { stationL, stationL_count },
    { stationM, stationM_count },
    { stationN, stationN_count },
    { stationO, stationO_count },
    { stationP, stationP_count },
    { stationQ, stationQ_count },
    { stationR, stationR_count },
    { stationS, stationS_count },
    { stationT, stationT_count },
    { stationU, stationU_count },
    { stationV, stationV_count },
    { stationW, stationW_count },
    { stationX, stationX_count },
    { stationY, stationY_count },
    { stationZ, stationZ_count }
};

#endif // STATIONS_H
