// Common station data structures shared by both data clients
#pragma once
#include <Arduino.h>

#define MAXBOARDMESSAGES 4
#define MAXMESSAGESIZE 400
#define MAXCALLINGSIZE 620
#define MAXCALLINGCRSSIZE 120
#define MAXBOARDSERVICES 9
#define MAXLOCATIONSIZE 85
#define MAXBUSTUBELOCATIONSIZE 50
#define MAXFILTERSIZE 25
#define MAXLINESIZE 20
#define MAXTUBEBUSREADSERVICES 20
#define MAXSERVICEIDSIZE 18
#define MAXOPCOSIZE 50
#define MAXCOACHESPERSERVICE 18

#define MAXKEYNAMESIZE 50
#define MAXRESULTMESSAGESIZE 80

#define MAXWEATHERSIZE 50

#define OTHER 0
#define TRAIN 1
#define BUS 2


struct stnMessages {
    int numMessages;
    char messages[MAXBOARDMESSAGES][MAXMESSAGESIZE];
};

struct coaches {
  char number[4];
  byte data;
};

struct rdService {
    char sTime[6];
    char destination[MAXLOCATIONSIZE];
    char destinationCrs[4];
    char via[MAXLOCATIONSIZE];  // also used for line name for TfL
    char viaCrs[4];
    char viaCrs2[4];
    char etd[11];
    char platform[4];
    bool isCancelled;
    bool isDelayed;
    int trainLength;
    byte classesAvailable;
    char opco[50];
    char opcoId[4];
    char serviceId[MAXSERVICEIDSIZE];
    bool atPlatform;
    int serviceType;
    int timeToStation;  // Only for TfL
  };

  struct rdStation {
    char location[MAXLOCATIONSIZE];
    bool platformAvailable;
    int numServices;
    bool boardChanged;  // Only for TfL
    char calling[MAXCALLINGSIZE];   // Only store the calling stops for the first service returned
    char callingCrs[MAXCALLINGCRSSIZE];   // Only store the calling stops for the first service returned
    char origin[MAXLOCATIONSIZE]; // Only store the origin for the first service returned
    char originCrs[4]; // Only store the origin for the first service returned
    coaches coach[MAXCOACHESPERSERVICE];  // Only store coach data for the first service returned
    char serviceMessage[MAXMESSAGESIZE];  // Only store the service message for the first service returned
    rdService service[MAXBOARDSERVICES];
  };

  // Rail structure for data downloads
  struct rdiService {
    char sTime[6];
    char destination[MAXLOCATIONSIZE];
    char destinationCrs[4];
    char via[MAXLOCATIONSIZE];
    char viaCrs[4];
    char viaCrs2[4];
    char origin[MAXLOCATIONSIZE];
    char originCrs[4];
    char etd[11];
    char platform[4];
    bool isCancelled;
    bool isDelayed;
    int trainLength;
    byte classesAvailable;
    coaches coach[MAXCOACHESPERSERVICE];
    char opco[50];
    char opcoId[4];
    char calling[MAXCALLINGSIZE];
    char callingCrs[MAXCALLINGCRSSIZE];
    char serviceMessage[MAXMESSAGESIZE];
    int serviceType;
    char serviceID[18];
    char sortTime[6];
    int sortOrder;
    bool atPlatform;
  };

  struct rdiStation {
    char location[MAXLOCATIONSIZE];
    bool platformAvailable;
    int numServices;
    rdiService service[MAXBOARDSERVICES];
  };

  // Common structure for tube/bus data downloads
    struct busTubeService {
      char destinationName[MAXBUSTUBELOCATIONSIZE];
      char currentLocation[MAXBUSTUBELOCATIONSIZE];
      char lineName[MAXLINESIZE];
      int timeToStation;
      char scheduled[6];
      char expected[6];
      char sortTime[6];
  };

  struct busTubeStation {
      int numServices;
      busTubeService service[MAXTUBEBUSREADSERVICES];
  };

  // Common data buffers for parsing JSON
  struct sharedBufferSpace {
    char currentKey[MAXKEYNAMESIZE];
    char objectCurrentKey[MAXKEYNAMESIZE];
    char currentPath[(MAXKEYNAMESIZE*2+1)];
    char arrayName[(MAXKEYNAMESIZE*2)+1];
    char lastResultMessage[MAXRESULTMESSAGESIZE];
  };
