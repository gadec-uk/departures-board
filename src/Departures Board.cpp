/*
 * Departures Board (c) 2025-2026 Gadec Software
 *
 * https://github.com/gadec-uk/departures-board
 *
 * This work is licensed under Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International.
 * To view a copy of this license, visit https://creativecommons.org/licenses/by-nc-sa/4.0/
 *
 * ESP32 "Mini" Board with 3.12" 256x64 OLED Display Panel with SSD1322 controller on-board.
 *
 * OLED PANEL     ESP32 MINI
 * 1 VSS          GND
 * 2 VCC_IN       3.3V
 * 4 D0/CLK       IO18
 * 5 D1/DIN       IO23
 * 14 D/C#        IO5
 * 16 CS#         IO26
 *
 * Optional TTP223 touch sensor connection:
 *
 * TTP223         ESP32 MINI
 * GND            GND
 * VCC            3.3V
 * I/O            IO34
 *
 * Optional DFPlayer Mini connection:
 *
 * DFPlayer       ESP32 MINI
 * GND            GND
 * VCC            VCC (5V)
 * RX             IO17
 * TX             IO22
 * BUSY           IO21
 *
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <StreamString.h>
#include <Ticker.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <HTTPUpdateGitHub.h>
#include <FS.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <weatherClient.h>
#include <sharedDataStructs.h>
#include <responseCodes.h>
#include <raildataXmlClient.h>
#include <rdmRailClient.h>
#include <TfLdataClient.h>
#include <busDataClient.h>
#include <githubClient.h>
#include <rssClient.h>
#include <touchSensor.h>
#include <customFonts.h>
#include <webgui/webgraphics.h>
#include <webgui/index.h>
#include <webgui/keys.h>
#include <webgui/editrss.h>
#include <webgui/rss.h>
#include <webgui/dir.h>
#include <webgui/upload.h>
#include <webgui/update.h>
#include <gfx/xbmgfx.h>
#include <cstring>
#include <cctype>

#include <SPI.h>
#include <U8g2lib.h>

#include <DFPlayer.h>
#include <speechpack.h>

#define msDay 86400000 // 86400000 milliseconds in a day
#define msHour 3600000 // 3600000 milliseconds in an hour
#define msMin 60000 // 60000 milliseconds in a second

static AsyncWebServer server(80); // Hosting the Web GUI

// Shorthand for response formats
static const char contentTypeJson[] = "application/json";
static const char contentTypeText[] = "text/plain";
static const char contentTypeHtml[] = "text/html";

// Using NTP to set and maintain the clock
static struct tm timeinfo;
static const char ukTimezone[] = "GMT0BST,M3.5.0/1,M10.5.0";

// Default hostname
static const char defaultHostname[] = "DeparturesBoard";

#define SCREEN_WIDTH 256 // OLED display width, in pixels
#define SCREEN_HEIGHT 64 // OLED display height, in pixels
#define DIMMED_BRIGHTNESS 1 // OLED display brightness level when in sleep/screensaver mode

U8G2_SSD1322_NHD_256X64_F_4W_HW_SPI u8g2(U8G2_R0, /* cs=*/ GPIO_NUM_26, /* dc=*/ GPIO_NUM_5, /* reset=*/ U8X8_PIN_NONE);

// Vertical line positions on the OLED display (National Rail)
#define LINE0 0
#define LINE1 13
#define LINE2 28
#define LINE3 41
#define LINE4 55

// Vertical line positions on the OLED display (Underground)
#define ULINE0 0
#define ULINE1 15
#define ULINE2 28
#define ULINE3 41
#define ULINE4 56

#define MAX_IGNORED_ERRORS 4

static Ticker restartTimer; // used to schedule reboots

// Service attribution texts
static const char nrAttributionn[] = "Powered by National Rail Enquiries";
static const char rdgAttribution[] = "Powered by Rail Delivery Group";
static const char btAttribution[] = "Powered by bustimes.org";

// National Rail problem reason hints. The order must not be changed.
static const char* problemReasons[] = {
  "operational incident",
  "obstruction on the",
  "shortage of train drivers",
  "shortage of train crew",
  "fault on the train",
  "signalling",
  "fire next to",
  "hitting an obstruction",
  "trespassers",
  "late running train",
  "train crew being delayed",
  "engineering works",
  "fault on this train",
  "tree blocking",
  "fault with barriers",
  "overcrowding",
  "congestion",
  "police",
  "speed restriction",
  "train crew being unavailable",
  "urgent repairs",
  "safety inspection",
  "shortage of train managers",
  "severe weather",
  "broken down train",
  "passenger being taken ill",
  "train driver being taken ill",
  "fault on a train",
  "animals on the railway",
  "problem currently under",
  "points failure",
  "damage to the overhead",
  "communication alarm",
  "emergency services",
  "change to the timetable",
  "more trains than usual needing",
  "colliding with a bridge",
  "fire at a station",
  "electricity supply",
  "late from the depot",
  "shortage of train conductors",
  "fire on property",
  "broken rail"
};

static const size_t NUM_REASONS = sizeof(problemReasons) / sizeof(problemReasons[0]);

#define SCREENSAVERINTERVAL 8000      // How often the screen is changed in sleep mode (ms - 8 seconds)
#define DATAUPDATEINTERVAL 60000      // How often we fetch data from National Rail (ms - 1 min) - "default" option
#define FASTDATAUPDATEINTERVAL 35000  // How often we fetch data from National Rail (ms - 35 secs) - "fast" option
#define UGDATAUPDATEINTERVAL 30000    // How often we fetch data from TfL (ms - 30 secs)
#define BUSDATAUPDATEINTERVAL 45000   // How often we fetch data from bustimes.org (ms - 45 secs)
#define RSSUPDATEINTERVAL 600000      // How often to refresh the RSS feed (ms - 10 mins)
#define WEATHERUPDATEINTERVAL 1200000 // How often to update the weather forecast (ms - 20 mins)

// Reusable data transfer structures
rdiStation xfrStation;
stnMessages xfrMessages;
busTubeStation xfrBusTubeStation;
sharedBufferSpace jsonKeyBuffer;

// Station Data (shared)
rdStation station;
// Station Messages (shared)
stnMessages messages;

// Data transfer clients
rdmRailClient rdmRailData(&xfrStation,&xfrMessages,&jsonKeyBuffer);
raildataXmlClient darwinRailData(&xfrStation,&xfrMessages,&jsonKeyBuffer);
TfLdataClient tfldata(&xfrBusTubeStation,&xfrMessages,&jsonKeyBuffer);
busDataClient busdata(&xfrBusTubeStation,&jsonKeyBuffer);
weatherClient currentWeather(&jsonKeyBuffer);
rssClient rss(&jsonKeyBuffer);
github ghUpdate(&jsonKeyBuffer);

static char weatherMsg[MAXWEATHERSIZE];

// Audio
DFPlayer mp3Player(Serial2,21);

#define MAX_QUEUE_SIZE 60
QueueHandle_t audioQueue;
struct AudioCommand {
    uint8_t folderNumber;
    uint8_t fileNumber;
    uint16_t delay;
};

typedef struct {
    uint8_t folder;
    uint8_t file;
} SearchResult;


// Bit and bobs
static unsigned long timer = 0;
static bool isSleeping = false;            // Is the screen sleeping (showing the "screensaver")
static bool sleepEnabled = false;          // Is overnight sleep enabled?
static bool forcedSleep = false;           // Is the system in manual sleep mode?
static bool forcedAwake = false;           // Was the system woken by touch sensor?
static unsigned long screensaverTimer = 0; // Changing the screensaver display
static int stayAwakeSeconds = 300;         // How long to force stay awake since last tap
static bool sleepClock = true;             // Showing the clock in sleep mode?
static bool useNSEclockForSleep = false;   // Use the large NSE clock in "sleep" mode?
static byte longPressAction = 0;           // Long press setting
static byte doublePressAction = 0;         // Double press setting
static bool showClockNoServices = false;   // Show the NSE clock when no train services at location
static bool noServiceClockIsActive = false;// NSE clock is active due to no services at location
static bool NSEclockIsActive = false;      // Is the large NSE clock active
static bool softResetNeeded = false;       // Is a soft reset pending?
static bool manualUpdateCheck = false;     // Has the GUI requested a firmware update check
static bool showDataIcon = false;          // Show the data transfer indicator?
static bool updateIconVisible = false;     // Is the data update icon visible?
static bool dateEnabled = false;           // Showing the date on screen?
static bool weatherEnabled = false;        // Showing weather at station location. Requires an OpenWeatherMap API key.
static bool enableBus = false;             // Include Bus services on the board?
static bool firmwareUpdates = true;        // Check for and install firmware updates automatically at boot?
static bool dailyUpdateCheck = false;      // Check for and install firmware updates at midnight?
static int dayTime = 480;                  // Time (in minutes) at which day time begins
static int nightTime = 1320;               // Time (in minutes) at which night time begins
static bool isNightTime = false;           // Is is night time now?
static int sleepStarts = 1380;             // Time (in minutes) at which the overnight sleep (screensaver) begins
static int sleepEnds = 360;                // Time (in minutes) at which the overnight sleep (screensaver) ends
static int brightness = 50;                // Day time brightness level of the OLED screen
static int brightnessNight = 50;           // Night time brightness level of the OLED screen
static unsigned long lastWiFiReconnect=0;  // Last WiFi reconnection time (millis)
static bool firstLoad = true;              // Are we loading for the first time (no station config)?
static int prevProgressBarPosition=0;      // Used for progress bar smooth animation
static int startupProgressPercent;         // Initialisation progress
static bool wifiConnected = false;         // Connected to WiFi?
volatile unsigned long nextDataUpdate = 0; // Next National Rail update time (millis)
static int dataLoadSuccess = 0;            // Count of successful data downloads
static int dataLoadFailure = 0;            // Count of failed data downloads since last success
static int dataLoadFailureTotal = 0;       // Total number of failed data downloads
static unsigned long lastLoadFailure = 0;  // When the last failure occurred
static bool noDataLoaded = true;           // True if no data received for the location
static unsigned long lastDataLoadTime = 0; // Timestamp of last data load
static long apiRefreshRate = DATAUPDATEINTERVAL; // User selected refresh rate for National Rail API (90/45 secs)
static int dateWidth;                      // Width of the displayed date in pixels
static int dateDay;                        // Day of the month of displayed date
static bool noScrolling = false;           // Suppress all horizontal scrolling
static bool flipScreen = false;            // Rotate screen 180deg
static String timezone = "";               // custom (non UK) timezone for the clock
static bool hidePlatform = false;          // Hide platform numbers on Rail board?
static bool hideOrdinals = false;          // Hide service ordinals (2nd, 3rd, 4th etc.)
static bool useTallFont = true;            // Use the tall font for the primary service line (Rail)
static bool showLastSeen = false;          // Include last reported arrival after the calling at list
static bool showCallingTimes = true;       // Add scheduled/expected times to calling at list
static bool showFullCalling = true;        // Wait for the "Calling at" list to finish scrolling before changing the primary service
static bool showFullMsgs = true;           // Wait for the current service message or RSS feed to finish scrolling before changing primary service
static bool showServiceMsgs = true;        // Show station and service messages (rail/tube)
static bool showFormation = true;          // Show formation diagrams when available
static bool showTubeCurrentLocation=false; // Show the current location of the primary tube service
static int nrTimeOffset = 0;               // Offset minutes for Rail departures display
static int prevUpdateCheckDay;             // Day of the month the last daily firmware update check was made
static unsigned long fwUpdateCheckTimer=0; // Next time to check if the day has rolled over for firmware update check
static bool apiKeys = false;               // Does apikeys.json exist?
static bool touchEnabled = false;          // TTP223 Touch Sensor installed?
static bool useRDMclient = false;          // Use the new Rail Data Marketplace API instead of Darwin Lite
static int maxRailServices = MAXBOARDSERVICES; // Allows user override of number of service to show
static bool audioInitialised = false;      // Was the audio system setup OK?
static bool enableAudioAnnouncements = false;  // Audio announcements are active
static bool enableAudioCallingList = true; // Announce the "calling at" stations list
static bool enableSecAnnouncments = false; // Include safety & security announcements
static uint8_t lastSecMessage = 0;         // Previous security announcement
static uint8_t audioVolume = 22;           // Day time Audio volume (0 to 30)
static uint8_t audioVolumeNight = 15;      // Night time Audio volume (0 to 30)
static bool audioMuted = false;            // Has the user muted the audio
static unsigned long lastAnnouncement = 0; // Time of last audio announcement
static unsigned long lastSecAnnouncement = 0; // Time of last security announcement
static unsigned long limitTalk = 0;        // Minimum time (ms) between audio announcements
static byte voice = 1;                     // Which speechpack to use (1 or 2)
static int DFStatus = -2;                  // How the DFPlayer responded to a reset
static uint16_t DFError = 0;               // DFPlayer error code (if any)
static bool testingDF = false;             // DFPlayer test is running
static int DfTestResults[10];
static bool enableScheduler = false;
static bool enableCarousel = false;
static int numCarouselSlots = 0;
static int currentCarouselSlot = 0;
static int numScheduleSlots = 0;
static int currentScheduleSlot = 0;
static unsigned long nextSchedulerCheck = 0;
static char hostname[33];                  // Network hostname (mDNS)
static char myUrl[24];                     // Stores the board's own url
static bool usePassword = false;           // Password protect the web config?
static char loginName[17];                 // Web inteface username
static char loginPass[17];                 // Web interface password
static char currentServiceId[MAXSERVICEIDSIZE] = ""; // Stores the service ID of the currently announced service

// WiFi Manager status
static bool wifiConfigured = false;        // Has WiFi Manager used the captive portal

// Station Board Data
static char locationCode[13];              // CRS, Naptan or Atco code of active location
static char locationName[MAXLOCATIONSIZE]; // Station/Bus stop long name
static char locationFilter[MAXFILTERSIZE];
static char locationCleanFilter[MAXFILTERSIZE];
static float locationLat=0;
static float locationLon=0;
static bool railIsSet = false;
static bool tubeIsSet = false;
static bool busIsSet = false;
static bool schedulerActive = false;
static bool carouselActive = false;
static int activeSlotEventTime;
static int nextSlotEventTime;

static char nrToken[37] = "";              // National Rail Darwin Lite Tokens are in the format nnnnnnnn-nnnn-nnnn-nnnn-nnnnnnnnnnnn, where each 'n' represents a hexadecimal character (0-9 or a-f).
static String rdmDeparturesApiKey = "";    // RDM Consumer key for DeparturesBoard API
static String rdmServiceApiKey = "";       // RDM Consumer key for ServiceDetails API
static char tflAppKey[33] = "";            // TfL app_key (not usually needed)
static char callingCrsCode[4] = "";        // Station code to filter routes on
static char callingStation[45] = "";       // Calling filter station friendly name
static char lineId[33];                    // Underground line to filter on
static char lineDirection[9];              // Underground direction filter
static int busDestX;                       // Variable margin for bus destination

enum boardModes {
  MODE_LOADCONFIG = -1,
  MODE_NEXTMODE = -2,
  MODE_NEXTSCHEDULE = -3,
  MODE_RAIL = 0,
  MODE_TUBE = 1,
  MODE_BUS = 2
};
boardModes boardMode = MODE_RAIL;

// National Rail entry point
#define MAXHOSTSIZE 48                     // Maximum size of the wsdl Host
#define MAXAPIURLSIZE 48                   // Maximum size of the wsdl url
static char wsdlHost[MAXHOSTSIZE];         // wsdl Host name
static char wsdlAPI[MAXAPIURLSIZE];        // wsdl API url

// Coach class availability
static const char firstClassSeating[] = " First class seating only.";
static const char standardClassSeating[] = " Standard class seating only.";
static const char dualClassSeating[] = " First and Standard class seating available.";

// Animation
#define frameTimeRail 25
#define frameTimeTube 18
#define frameTimeBus 40
static int numMessages=0;
static int scrollStopsXpos = 0;
static int scrollStopsYpos = 0;
static int scrollStopsLength = 0;
static bool isScrollingStops = false;
static bool isShowingCalling = false;
static int currentMessage = 0;
static int prevMessage = 0;
static int prevScrollStopsLength = 0;
static long delayMs;
static char line2[5+MAXBOARDMESSAGES][MAXCALLINGSIZE+12];
static int msgLine;
static int msgWidth;
static int msgMargin;

// Line 3 (additional services)
static int line3Service = 0;
static int scrollServiceYpos = 0;
static bool isScrollingService = false;
static int prevService = 0;
static bool isShowingVia=false;
static unsigned long serviceTimer=0;
static unsigned long viaTimer=0;
static bool showingMessage = false;

// TfL/bus specific animation
static int scrollPrimaryYpos = 0;
static bool isScrollingPrimary = false;
static bool attributionScrolled = false;

static char displayedTime[9] = "";        // The currently displayed time
static char currentTime[9] = "";          // The current time (keep updated in loop)
static unsigned long lastTimeUpdate = 0;
static unsigned long refreshTimer = 0;

// Weather Stuff
static unsigned long nextWeatherUpdate = 0;            // When the next weather update is due
static char openWeatherMapApiKey[33] = "";             // If no OWM API key is provided, we use Open-Meteo weather data

// RSS Client
static bool rssEnabled = false;                        // Add RSS feed to the messages
static bool rssPriority = false;                       // Prioritise RSS feed
static unsigned long nextRssUpdate = 0;                // When the next RSS update is due
static String rssURL;                                  // RSS URL to use
static String rssName;                                 // Name of feed for atrribution
static char rssMessage[MAXMESSAGESIZE] = "";           // Holds the current, formatted, RSS message

// Optional TTP223 touch sensor / push button
touchSensor button(GPIO_NUM_34);

// FreeRTOS Task Handle and Status Flags
TaskHandle_t fetchTaskHandle = NULL;
volatile bool fetchComplete = false;
volatile bool fetchInProgress = false;
volatile bool rssFetchComplete = false;
volatile bool weatherFetchComplete = false;
volatile int lastUpdateResult = UPD_SUCCESS;
volatile int lastWeatherUpdateResult = UPD_SUCCESS;
volatile int lastRssUpdateResult = UPD_SUCCESS;
volatile bool isBusy = false;
volatile unsigned long playDelay = 0;

enum fetchModes {
  FETCH_BOARD = 0,
  FETCH_WEATHER = 1,
  FETCH_RSS = 2
};
fetchModes fetchMode = FETCH_BOARD;

/*
 * Audio Helpers
*/
bool find_station_by_crs(const char *icrs_code, SearchResult *result) {

  if (!icrs_code || strlen(icrs_code) < 3 || !result) return false;

  char crs_code[4];
  // Check for special code conversions
  if (strcmp(icrs_code,"XCB")==0) strcpy(crs_code,"ABA"); // Aberdare Platform 2
  else strcpy(crs_code,icrs_code);

  // Determine 0-based letter index ('A' -> 0, 'B' -> 1, ..., 'Z' -> 25)
  char first_char = toupper((unsigned char)crs_code[0]);
  if (first_char < 'A' || first_char > 'Z') return false;
  int letter_idx = first_char - 'A';

  const LetterIndex *letter_entry = &master_station_index[letter_idx];
  if (!letter_entry->chunks || letter_entry->count == 0) return false; // No stations exist for this letter

  // Ensure CRS code is all uppercase for standard string comparison
  char target[4] = {
    (char)toupper((unsigned char)crs_code[0]),
    (char)toupper((unsigned char)crs_code[1]),
    (char)toupper((unsigned char)crs_code[2]),
    '\0'
  };

  // Iterate through chunks for this letter
  for (size_t c = 0; c < letter_entry->count; c++) {
    const char *lookup_str = letter_entry->chunks[c].code;
    int total_len = strlen(lookup_str);

    for (int i = 0; i < total_len; i += 3) {
      if (strncmp(&lookup_str[i], target, 3) == 0) {
          result->folder = letter_entry->chunks[c].folder;
          result->file = (i / 3) + 1; // 1-based index (001.mp3, 002.mp3...)
          return true;
      }
    }
  }
  return false; // CRS code not found
}

bool find_opco_code(const char *code, SearchResult *result) {
  if (!code || !result || strlen(code) != 2) return false;

  // Search through all chunks in short_codes
  for (size_t c = 0; c < opcos_codes_count; c++) {
    const char *lookup_str = opcos_codes[c].code;
    int total_len = strlen(lookup_str);

    // Advance in 2-character increments
    for (int i = 0; i < total_len; i += 2) {
      if (strncmp(&lookup_str[i], code, 2) == 0) {
        result->folder = opcos_codes[c].folder;
        result->file = (i / 2) + 1;
        return true;
      }
    }
  }
  return false; // OPCO code not found
}

bool find_short_code(const char *code, SearchResult *result) {
  if (!code || !result) return false;

  size_t len = strlen(code);
  if (len == 0 || len > 3) return false;

  // Build a 3-character target string padded with trailing spaces
  char target[4] = {' ', ' ', ' ', '\0'};
  for (size_t i = 0; i < len; i++) {
    target[i] = (char)toupper((unsigned char)code[i]);
  }

  // Search through all chunks in short_codes
  for (size_t c = 0; c < short_codes_count; c++) {
    const char *lookup_str = short_codes[c].code;
    int total_len = strlen(lookup_str);

    // Advance in 3-character increments
    for (int i = 0; i < total_len; i += 3) {
      if (strncmp(&lookup_str[i], target, 3) == 0) {
        result->folder = short_codes[c].folder;
        result->file = (i / 3) + 1; // 1-based file index (001.mp3, 002.mp3)
        return true;
      }
    }
  }
  return false; // Code not found
}

bool addAudioToQueue(uint8_t folderNumber, uint8_t fileNumber, uint16_t delay = 0) {

  if (!audioInitialised || !enableAudioAnnouncements) {
    isBusy = false;
    return false;
  }

  AudioCommand cmd;
  cmd.delay = delay;
  cmd.folderNumber = folderNumber + ((voice-1) * 40);
  cmd.fileNumber = fileNumber;

  if (xQueueSend(audioQueue, &cmd, pdMS_TO_TICKS(100)) != pdTRUE) {
    log_e("Warning: Audio queue is full! Could not send '%d/%d'",folderNumber,fileNumber);
    return false;
  } else {
    // Audio queued OK
    return true;
  }
}

bool addNumberToAudioQueue(int num, uint16_t delay = 0) {
  char speechFile[4];
  char digits[3];
  bool result = false;
  SearchResult res;

  if (!audioInitialised || !enableAudioAnnouncements) return false;

  if (num<0 || num>100) return false;

  if (num<60) {
    // number
    if (num==0) strcpy(speechFile,"ZO"); // "zero"
    else sprintf(speechFile,"%d",num);

    if (find_short_code(speechFile, &res)) result = addAudioToQueue(res.folder,res.file,delay);
  } else if (num==100) {
    if (find_short_code("1", &res)) result = addAudioToQueue(res.folder,res.file,delay);
    if (find_short_code("00", &res)) result = result && addAudioToQueue(res.folder,res.file,delay);
  } else {
    // "70,80,90"
    sprintf(digits,"%02d",num);
    sprintf(speechFile,"%c0",digits[0]);
    if (find_short_code(speechFile, &res)) result = addAudioToQueue(res.folder,res.file,delay);
    if (digits[1] != '0') {
      sprintf(speechFile,"%c",digits[1]);
      if (find_short_code(speechFile, &res)) result = result && addAudioToQueue(res.folder,res.file,delay);
    }
  }

  return result;
}

/*
 * Graphics helper functions for OLED panel
*/
void blankArea(int x, int y, int w, int h) {
  u8g2.setDrawColor(0);
  u8g2.drawBox(x,y,w,h);
  u8g2.setDrawColor(1);
}

int getStringWidth(const char *message) {
  return u8g2.getStrWidth(message);
}

void drawTruncatedText(const char *message, int line, int x) {
  char buff[strlen(message)+4];
  int maxWidth = SCREEN_WIDTH - 6 - x;
  strcpy(buff,message);
  int i = strlen(buff);
  while (u8g2.getStrWidth(buff)>maxWidth && i) buff[i--] = '\0';
  strcat(buff,"...");
  u8g2.drawStr(x,line,buff);
}

void centreText(const char *message, int line, int margin=0, int maxWidth = SCREEN_WIDTH) {
  int width = u8g2.getStrWidth(message);
  if (width<=maxWidth) u8g2.drawStr(((maxWidth-width)/2)+margin,line,message);
  else drawTruncatedText(message,line,0);
}

void drawProgressBar(int percent) {
  int newPosition = (percent*190)/100;
  u8g2.drawFrame(32,36,192,12);
  if (prevProgressBarPosition>newPosition) {
    for (int i=prevProgressBarPosition;i>=newPosition;i--) {
      u8g2.setDrawColor(0);
      u8g2.drawBox(33,37,190,10);
      u8g2.setDrawColor(1);
      u8g2.drawBox(33,37,i,10);
      u8g2.updateDisplayArea(0,3,32,3);
      delay(5);
    }
  } else {
    for (int i=prevProgressBarPosition;i<=newPosition;i++) {
      u8g2.setDrawColor(0);
      u8g2.drawBox(33,37,190,10);
      u8g2.setDrawColor(1);
      u8g2.drawBox(33,37,i,10);
      u8g2.updateDisplayArea(0,3,32,3);
      delay(5);
    }
  }
  prevProgressBarPosition=newPosition;
}

void progressBar(const char *text, int percent) {
  u8g2.setFont(NatRailSmall9);
  blankArea(0,24,256,25);
  centreText(text,24);
  drawProgressBar(percent);
}

void drawFirmware() {
  char firmware[16];
  sprintf(firmware,"B%d.%d-W%d.%d",VERSION_MAJOR,VERSION_MINOR,WEBAPPVER_MAJOR,WEBAPPVER_MINOR);
   u8g2.drawStr(0,53,firmware);
}

void drawStartupHeading() {
  u8g2.setFont(NatRailTall12);
  centreText("Departures Board",0);
  u8g2.setFont(NatRailSmall9);
  drawFirmware();
}

void updateSystemIcons() {
  if (noServiceClockIsActive || firstLoad || isSleeping) return;
  char icons[4];
  icons[0] = '\0';
  blankArea(0,51,27,13);
  if (audioMuted) strcpy(icons,"\x83");
  if (fetchInProgress && showDataIcon) {
    strcat(icons,"}");
    updateIconVisible = true;
  } else updateIconVisible = false;
  if (!wifiConnected) strcat(icons,"\x7F");
  if (icons[0]) {
    u8g2.setFont(NatRailTall12);
    u8g2.drawStr(0,51,icons);
    if (boardMode == MODE_TUBE) u8g2.setFont(Underground10);
    else u8g2.setFont(NatRailSmall9);
  }
  u8g2.updateDisplayArea(0,6,4,2);
}

void drawStationHeader(const char *stopName, const char *callingStopName, const char *platFilter, const int timeOffset) {

  // Clear the top line
  if (boardMode == MODE_TUBE || boardMode == MODE_BUS) {
    blankArea(0,ULINE0,256,ULINE1-1);
  } else {
    blankArea(0,LINE0,256,LINE1-1);
  }

  u8g2.setFont(NatRailSmall9);
  char boardTitle[95];
  strlcpy(boardTitle,stopName,sizeof(boardTitle));
  if (timeOffset || platFilter[0] || callingStopName[0]) strlcat(boardTitle," ",sizeof(boardTitle));

  if (timeOffset) {
    char offset[9];
    sprintf(offset,"\x8F%+dm ",timeOffset);
    strlcat(boardTitle,offset,sizeof(boardTitle));
  }
  if (platFilter[0]) {
    strlcat(boardTitle,(boardMode == MODE_BUS)?"\x8E":"\x8D",sizeof(boardTitle));
    strlcat(boardTitle,platFilter,sizeof(boardTitle));
    strlcat(boardTitle," ",sizeof(boardTitle));
  }
  if (callingStopName[0]) {
    strlcat(boardTitle,"(\x81",sizeof(boardTitle));
    strlcat(boardTitle,callingStopName,sizeof(boardTitle));
    strlcat(boardTitle,")",sizeof(boardTitle));
  }

  int titleOffset = 0;
  if (schedulerActive || carouselActive) titleOffset = 13;
  int boardTitleWidth = getStringWidth(boardTitle);

  if (dateEnabled) {
    int const dateY=55;
    // Get the date
    char sysTime[29];
    strftime(sysTime,29,"%a %d %b",&timeinfo);
    dateWidth = getStringWidth(sysTime);
    dateDay = timeinfo.tm_mday;
    if (callingStopName[0] || boardTitleWidth+dateWidth+10+titleOffset>=SCREEN_WIDTH) {
      blankArea(SCREEN_WIDTH-70,dateY,70,SCREEN_HEIGHT-dateY);
      u8g2.drawStr(SCREEN_WIDTH-dateWidth,dateY-1,sysTime); // Date bottom right
      if (boardTitleWidth+titleOffset < SCREEN_WIDTH) centreText(boardTitle,LINE0-1);
      else drawTruncatedText(boardTitle,LINE0-1,titleOffset);
    } else {
      u8g2.drawStr(SCREEN_WIDTH-dateWidth,LINE0-1,sysTime); // right-aligned date top
      if ((SCREEN_WIDTH-boardTitleWidth)/2 < dateWidth+8) {
        // station name left aligned
        u8g2.drawStr(titleOffset,LINE0-1,boardTitle);
      } else {
        centreText(boardTitle,LINE0-1);
      }
    }
  } else {
    if (boardTitleWidth+titleOffset < SCREEN_WIDTH) centreText(boardTitle,LINE0-1);
    else drawTruncatedText(boardTitle,LINE0-1,titleOffset);
  }

  if (titleOffset) u8g2.drawStr(0,LINE0-1,schedulerActive?"\x87":"\x88");
  updateSystemIcons();
}

// Draw a 7-segment digit at x,y with height h
void draw7Segment8(int x, int y, int h, char digit) {
  int w = (h * 7) / 10;    // Width is 70% of height
  int t = (h * 15) / 100;  // Thickness of the segments

  // Calculate uniform gap sizing between segments
  int g = (h >= 40) ? (h / 40) : 1;
  int half_h = h / 2;
  int gh1 = g / 2;
  int gh2 = g - gh1;

  // Helper lambda to draw a filled quadrilateral using two triangles.
  auto drawQuad = [&](int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3) {
    u8g2.drawTriangle(x0, y0, x1, y1, x2, y2);
    u8g2.drawTriangle(x0, y0, x2, y2, x3, y3);
  };

  // Top Segment
  if (strchr("02356789",digit) != nullptr)
    drawQuad(x + g, y,
            x + w - g, y,
            x + w - t - g, y + t,
            x + t + g, y + t);

  // Top-Right Segment
  if (strchr("01234789",digit) != nullptr)
    drawQuad(x + w, y + g,
            x + w, y + half_h - gh1,
            x + w - t, y + half_h - gh1,
            x + w - t, y + t + g);

  // Bottom-Right Segment
  if (strchr("013456789",digit) != nullptr)
    drawQuad(x + w, y + half_h + gh2,
            x + w, y + h - g,
            x + w - t, y + h - t - g,
            x + w - t, y + half_h + gh2);

  // Bottom Segment
  if (strchr("0235689",digit) != nullptr)
    drawQuad(x + g, y + h,
            x + w - g, y + h,
            x + w - t - g, y + h - t,
            x + t + g, y + h - t);

  // Bottom-Left Segment
  if (strchr("0268",digit) != nullptr)
    drawQuad(x, y + half_h + gh2,
            x + t, y + half_h + gh2,
            x + t, y + h - t - g,
            x, y + h - g);

  // Top-Left Segment
  if (strchr("045689",digit) != nullptr)
    drawQuad(x, y + g,
            x + t, y + t + g,
            x + t, y + half_h - gh1,
            x, y + half_h - gh1);

  // Middle Segment
  if (strchr("2345689",digit) != nullptr)
    drawQuad(x + t + g, y + half_h - t / 2,
            x + w - t - g, y + half_h - t / 2,
            x + w - t - g, y + half_h + t / 2,
            x + t + g, y + half_h + t / 2);
}

// Draws the full screen, Network SouthEast style clock
void drawNSEclock(bool fullDraw = true) {
  char clockdigits[7];
  int top;
  sprintf(clockdigits,"%02d%02d%02d",timeinfo.tm_hour,timeinfo.tm_min,timeinfo.tm_sec);

  if (fullDraw) {
    u8g2.clearBuffer();
    top = 11;
  } else {
    top = 6;
    blankArea(8,top,248,41);
  }
  draw7Segment8(8,top,41,clockdigits[0]);
  draw7Segment8(50,top,41,clockdigits[1]);
  draw7Segment8(109,top,41,clockdigits[2]);
  draw7Segment8(151,top,41,clockdigits[3]);
  draw7Segment8(202,top+11,30,clockdigits[4]);
  draw7Segment8(229,top+11,30,clockdigits[5]);
  u8g2.drawFilledEllipse(190,top+21,4,4);
  u8g2.drawFilledEllipse(93,top+10,4,4);
  u8g2.drawFilledEllipse(93,top+30,4,4);

  if (fullDraw) u8g2.sendBuffer(); else u8g2.updateDisplayArea(1,0,31,6);
}

// Draw the NR clock (if the time has changed)
void drawCurrentTime() {
  char timeSeg[7];

  if (strcmp(displayedTime,currentTime)) {
    if (noServiceClockIsActive) drawNSEclock(false);
    else {
      u8g2.setFont(NatRailClockLarge9);
      blankArea(96,LINE4,64,SCREEN_HEIGHT-LINE4);
      strlcpy(timeSeg,currentTime,7);
      u8g2.drawStr(96,LINE4-1,timeSeg);
      u8g2.setFont(NatRailClockSmall7);
      strcpy(timeSeg,currentTime+6);
      u8g2.drawStr(144,LINE4+1,timeSeg);
      u8g2.setFont(NatRailSmall9);
      u8g2.updateDisplayArea(12,6,8,2);
      strcpy(displayedTime,currentTime);
      if (dateEnabled && timeinfo.tm_mday!=dateDay) {
        // Need to update the date on screen
        drawStationHeader(station.location,callingStation,locationFilter,nrTimeOffset);
        u8g2.sendBuffer();  // Just refresh on new date
      }
    }
  }
}

// Screensaver Screen
void drawSleepingScreen() {
  char sysTime[8];
  char sysDate[29];

  u8g2.setContrast(DIMMED_BRIGHTNESS);
  u8g2.clearBuffer();
  if (sleepClock) {
    sprintf(sysTime,"%02d:%02d",timeinfo.tm_hour,timeinfo.tm_min);
    strftime(sysDate,29,"%d %B %Y",&timeinfo);

    int offset = (getStringWidth(sysDate)-44)/2;
    u8g2.setFont(NatRailClockLarge9);
    int y = random(39);
    int x = random(SCREEN_WIDTH-getStringWidth(sysDate));
    u8g2.drawStr(x+offset,y,sysTime);
    u8g2.setFont(NatRailSmall9);
    u8g2.drawStr(x,y+13,sysDate);
  }
  u8g2.sendBuffer();
}

void showUpdateIcon(bool show) {
  if (!showDataIcon) return;
  if (show) {
    if (noServiceClockIsActive) {
      u8g2.setFont(NatRailSmall9);
      u8g2.drawStr(0,-2,"\x81");
    } else {
      u8g2.setFont(NatRailTall12);
      u8g2.drawStr(0,50,"}");
      if (boardMode == MODE_TUBE) u8g2.setFont(Underground10);
      else u8g2.setFont(NatRailSmall9);
    }
    updateIconVisible = true;
  } else {
    if (noServiceClockIsActive) blankArea(0,0,6,6); else blankArea(0,50,6,13);
    updateIconVisible = false;
  }
  if (noServiceClockIsActive) u8g2.updateDisplayArea(0,0,1,1); else u8g2.updateDisplayArea(0,6,1,2);
}

/*
 * Setup / Notification Screen Layouts
*/
void showSetupScreen() {
  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);
  centreText("Departures Board first-time setup",0);
  u8g2.setFont(NatRailSmall9);
  centreText("To configure Wi-Fi, please connect to the",18);
  centreText("the \"Departures Board\" network and go to",32);
  centreText("http://192.168.4.1 in a web browser.",46);
  u8g2.sendBuffer();
}

void showNoDataScreen() {
  noServiceClockIsActive = false;
  isScrollingPrimary = false;
  isScrollingService = false;
  isScrollingStops = false;
  firstLoad = true;
  noDataLoaded = true;
  station.numServices = 0;
  u8g2.clearBuffer();
  char msg[60];
  u8g2.setFont(NatRailTall12);
  switch (boardMode) {
    case MODE_RAIL:
      sprintf(msg,"No data available for station code \"%s\".",locationCode);
      break;
    case MODE_TUBE:
      strcpy(msg,"No data available for the selected station.");
      break;
    case MODE_BUS:
      strcpy(msg,"No data available for the selected bus stop.");
      break;
  }
  centreText(msg,-1);
  u8g2.setFont(NatRailSmall9);
  centreText("Please check you have selected a valid location",14);
  centreText("The last data load result was:",27);
  centreText(jsonKeyBuffer.lastResultMessage,40);
  sprintf(msg,"Failed server responses: %d",dataLoadFailure);
  centreText(msg,54);
  u8g2.sendBuffer();
}

void showSetupKeysHelpScreen() {
  u8g2.clearBuffer();
  char msg[60];
  u8g2.setFont(NatRailTall12);
  centreText("Departures Board Setup",-1);
  u8g2.setFont(NatRailSmall9);
  centreText("Next, you need to enter your API keys.",16);
  centreText("Please go to the URL below to start...",28);
  u8g2.setFont(NatRailTall12);
  centreText(myUrl,50);
  u8g2.sendBuffer();
}

void showSetupCrsHelpScreen() {
  u8g2.clearBuffer();
  char msg[60];
  u8g2.setFont(NatRailTall12);
  centreText("Departures Board Setup",-1);
  u8g2.setFont(NatRailSmall9);
  centreText("Next, you need to choose a location. Please",16);
  centreText("go to the URL below to choose a station...",28);
  u8g2.setFont(NatRailTall12);
  centreText(myUrl,50);
  u8g2.sendBuffer();
}

void showWsdlFailureScreen() {
  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);
  centreText("The National Rail data feed is unavailable.",-1);
  u8g2.setFont(NatRailSmall9);
  centreText("WDSL entry point could not be accessed, so the",14);
  centreText("Departures Board cannot be loaded.",26);
  centreText("Please try again later. :(",40);
  u8g2.sendBuffer();
}

void showTokenErrorScreen() {
  char msg[60];
  noServiceClockIsActive = false;
  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);
  switch (boardMode) {
    case MODE_RAIL:
      if (useRDMclient) {
        centreText("Access to the Rail Delivery Group api denied.",-1);
      } else {
        centreText("Access to the National Rail database denied.",-1);
        strcpy(nrToken,"");
      }
      break;
    case MODE_TUBE:
      centreText("Access to the TfL database denied.",-1);
      break;
    case MODE_BUS:
      centreText("Access to the bustimes database denied.",-1);
      break;
  }
  u8g2.setFont(NatRailSmall9);
  centreText("You must enter a valid api key, please",14);
  centreText("check you have entered it correctly below:",26);
  sprintf(msg,"%s/keys.htm",myUrl);
  centreText(msg,40);
  u8g2.sendBuffer();
}

void showCRSErrorScreen() {
  noServiceClockIsActive = false;
  u8g2.clearBuffer();
  char msg[60];
  u8g2.setFont(NatRailTall12);
  switch (boardMode) {
    case MODE_RAIL:
      sprintf(msg,"The station code \"%s\" is not valid.",locationCode);
      break;
    case MODE_TUBE:
      strcpy(msg,"The Underground station is not valid");
      break;
    case MODE_BUS:
      sprintf(msg,"The atco code \"%s\" is not valid.",locationCode);
      break;
  }
  centreText(msg,-1);
  u8g2.setFont(NatRailSmall9);
  centreText("Please ensure you have selected a valid station.",14);
  centreText("Go to the URL below to choose a station...",26);
  centreText(myUrl,40);
  u8g2.sendBuffer();
}

void showFirmwareUpdateWarningScreen(const char *msg) {
  char countdown[60];
  int x=SCREEN_WIDTH;
  int secs=30;
  unsigned long ticks,tocks;

  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);
  centreText("Firmware Update Available",-1);
  u8g2.setFont(NatRailSmall9);
  centreText("A new version of the Departures Board firmware",14);
  centreText("* DO NOT REMOVE THE POWER DURING THE UPDATE *",54);

  int msgWidth = getStringWidth(msg);
  if (msgWidth < SCREEN_WIDTH-8) {
    sprintf(countdown,"\"%s\"",msg);
    centreText(countdown,40);
  } else {
    sprintf(rssMessage,"\"%s\"",msg);
    while (strlen(rssMessage) + strlen(msg) + 3 < MAXMESSAGESIZE) {
      strcat(rssMessage,"\x90\"");
      strcat(rssMessage,msg);
      strcat(rssMessage,"\"");
    }
    msgWidth = getStringWidth(rssMessage);
    secs=45;
  }
  while (secs>=0) {
    sprintf(countdown,"will be installed in %d seconds. This provides:",secs);
    blankArea(0,26,SCREEN_WIDTH,10);
    centreText(countdown,26);
    if (msgWidth < SCREEN_WIDTH) {
      u8g2.sendBuffer();
      delay(1000);
      secs--;
    } else {
      ticks = millis()+1000;
      while (millis()<ticks) {
        tocks = millis() + 25;
        blankArea(0,40,SCREEN_WIDTH,10);
        u8g2.drawStr(x,40,rssMessage);
        u8g2.sendBuffer();
        x--;
        if (x < -msgWidth) x=SCREEN_WIDTH;
        while (millis()<tocks) delay(1);
      }
      secs--;
    }
  }
}

void showFirmwareUpdateProgress(int percent) {
  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);
  centreText("Firmware Update in Progress",-1);
  u8g2.setFont(NatRailSmall9);
  progressBar("Updating Firmware",percent);
  centreText("* DO NOT REMOVE THE POWER DURING THE UPDATE *",54);
  u8g2.sendBuffer();
}

void showUpdateCompleteScreen(const char *title, const char *msg1, const char *msg2, const char *msg3, int secs, bool showReboot) {
  char countdown[60];
  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);
  centreText(title,-1);
  u8g2.setFont(NatRailSmall9);
  centreText(msg1,14);
  centreText(msg2,26);
  centreText(msg3,40);
  if (showReboot) sprintf(countdown,"The system will restart in %d seconds.",secs);
  else sprintf(countdown,"The system will continue in %d seconds.",secs);
  centreText(countdown,54);
  u8g2.sendBuffer();
}

void showSwitchScreen() {
  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);

  if (carouselActive) centreText("Moving to next carousel slot",20);
  else if (schedulerActive) centreText("Moving to next scheduler slot",20);
  else centreText("Switching modes",20);
  u8g2.setFont(NatRailSmall9);
  centreText("Waiting for background process to complete...",42);
  u8g2.sendBuffer();
}

/*
 * Utility functions
*/

// Saves a file (string) to the FFS
bool saveFile(String fName, String fData) {
  File f = LittleFS.open(fName,"w");
  if (f) {
    f.println(fData);
    f.close();
    return true;
  } else return false;
}

// Loads a file (string) from the FFS
String loadFile(String fName) {
  File f = LittleFS.open(fName,"r");
  if (f) {
    String result = f.readString();
    f.close();
    return result;
  } else return "";
}

// Get the Build Timestamp of the running firmware
String getBuildTime() {
  char timestamp[22];
  char buildtime[11];
  struct tm tm = {};

  sprintf(timestamp,"%s %s",__DATE__,__TIME__);
  strptime(timestamp,"%b %d %Y %H:%M:%S",&tm);
  sprintf(buildtime,"%02d%02d%02d%02d%02d",tm.tm_year-100,tm.tm_mon+1,tm.tm_mday,tm.tm_hour,tm.tm_min);
  return String(buildtime);
}

int getTimeInMinutes() {
  return (timeinfo.tm_hour * 60 + timeinfo.tm_min);
}

void checkPostWebUpgrade() {
  JsonDocument doc;
  char prevFirmware[15] = "B0.0-W0.0";
  char prevGUI[8];
  char currentGUI[8];

  if (LittleFS.exists("/fw.json")) {
    File file = LittleFS.open("/fw.json", "r");
    if (file) {
      DeserializationError error = deserializeJson(doc, file);
      if (!error) {
        JsonObject settings = doc.as<JsonObject>();

        if (settings["fw"].is<const char*>()) {
          strlcpy(prevFirmware,settings["fw"],sizeof(prevFirmware));
        }
      }
      file.close();
    }
  }

  if (prevFirmware[0]) {
    sscanf(prevFirmware,"%*[^ -]-%s",prevGUI);
    sprintf(currentGUI,"W%d.%d",WEBAPPVER_MAJOR,WEBAPPVER_MINOR);
    if (strcmp(prevGUI,currentGUI)) {
      // clean up old/dev files
      progressBar("Cleaning up following upgrade",45);
      LittleFS.remove("/index_d.htm");
      LittleFS.remove("/index.htm");
      LittleFS.remove("/keys.htm");
      LittleFS.remove("/nrelogo.webp");
      LittleFS.remove("/rdglogo.webp");
      LittleFS.remove("/tfllogo.webp");
      LittleFS.remove("/btlogo.webp");
      LittleFS.remove("/tube.webp");
      LittleFS.remove("/nr.webp");
      LittleFS.remove("/favicon.svg");
      LittleFS.remove("/favicon.png");
      LittleFS.remove("/webver");
    }
  }
}

// Returns true if sleep mode is enabled and we're within the sleep period
bool isSnoozing() {
  if (forcedSleep || NSEclockIsActive) return true;
  if (forcedAwake) {
    if (button.secsSinceLastTap() >= stayAwakeSeconds) forcedAwake = false;
    else return false;
  }
  if (!sleepEnabled) return false;

  int myTime = getTimeInMinutes();
  if (sleepStarts > sleepEnds) {
    if ((myTime >= sleepStarts) || (myTime < sleepEnds)) return true; else return false;
  } else {
    if ((myTime >= sleepStarts) && (myTime < sleepEnds)) return true; else return false;
  }
}


// Returns true if it's night time
bool isItNightTime() {
  int myTime = getTimeInMinutes();
  if (nightTime > dayTime) {
    if ((myTime >= nightTime) || (myTime < dayTime)) return true; else return false;
  } else {
    if ((myTime >= nightTime) && (myTime < dayTime)) return true; else return false;
  }
}

// Set the volume / brightness to the correct values
void configDayNight() {
  if (isNightTime) {
    u8g2.setContrast(brightnessNight);
    if (audioInitialised) mp3Player.setVolume(audioVolumeNight);
  } else {
    u8g2.setContrast(brightness);
    if (audioInitialised) mp3Player.setVolume(audioVolume);
  }
}

// Stores/updates the url of our Web GUI
void updateMyUrl() {
  IPAddress ip = WiFi.localIP();
  snprintf(myUrl,sizeof(myUrl),"http://%u.%u.%u.%u",ip[0],ip[1],ip[2],ip[3]);
}

bool ensureAuthenticated(AsyncWebServerRequest* request) {
  if (!usePassword) return true;
  if (request->authenticate(loginName, loginPass)) return true;
  request->requestAuthentication();
  return false;
}

void streamScreenBMP(U8G2 &u8g2, AsyncWebServerRequest *request) {
  const uint8_t *buf = u8g2.getBufferPtr();
  if (!buf) {
    request->send(500, "text/plain", "U8g2 buffer unavailable");
    return;
  }

  // Physical buffer dimensions (256x64 for SSD1322)
  const uint16_t width         = u8g2.getBufferTileWidth() * 8;
  const uint16_t height        = u8g2.getBufferTileHeight() * 8;
  const uint32_t rowStride     = ((width + 31) / 32) * 4;
  const uint32_t pixelDataSize = rowStride * height;
  const uint32_t fileSize      = 62 + pixelDataSize;

  // Fixed 62-byte BMP header + 2-color palette (captured by value for async callbacks)
  const std::array<uint8_t, 62> header = {{
    // BITMAPFILEHEADER (14 bytes)
    'B', 'M',
    (uint8_t)(fileSize), (uint8_t)(fileSize >> 8),
    (uint8_t)(fileSize >> 16), (uint8_t)(fileSize >> 24),
    0, 0, 0, 0,
    62, 0, 0, 0,

    // BITMAPINFOHEADER (40 bytes)
    40, 0, 0, 0,
    (uint8_t)(width), (uint8_t)(width >> 8),
    (uint8_t)(width >> 16), (uint8_t)(width >> 24),
    (uint8_t)(height), (uint8_t)(height >> 8),
    (uint8_t)(height >> 16), (uint8_t)(height >> 24),
    1, 0,
    1, 0,
    0, 0, 0, 0,
    (uint8_t)(pixelDataSize), (uint8_t)(pixelDataSize >> 8),
    (uint8_t)(pixelDataSize >> 16), (uint8_t)(pixelDataSize >> 24),
    0, 0, 0, 0,
    0, 0, 0, 0,
    2, 0, 0, 0,
    2, 0, 0, 0,
    // Color Table (8 bytes, BGRA)
    0x00, 0x00, 0x00, 0x00, // Index 0: Black (pixel off)
    0xFF, 0xFF, 0xFF, 0x00  // Index 1: White (pixel on)
  }};

  AsyncWebServerResponse *response = request->beginResponse(
    "image/bmp",
    fileSize,
    [buf, width, height, rowStride, fileSize, header](uint8_t *buffer, size_t maxLen, size_t index) -> size_t {
      if (index >= fileSize) return 0;

      const size_t bytesToWrite = (maxLen < (fileSize - index)) ? maxLen : (fileSize - index);

      for (size_t i = 0; i < bytesToWrite; i++) {
        const size_t pos = index + i;

        if (pos < header.size()) {
          buffer[i] = header[pos];
        } else {
          const size_t   dataOffset = pos - header.size();
          const uint16_t bmpRow     = dataOffset / rowStride;
          const uint16_t rowByte    = dataOffset % rowStride;
          const uint16_t y          = (height - 1) - bmpRow; // BMP stores rows bottom-to-top
          const uint16_t xStart     = rowByte * 8;

          uint8_t outByte = 0;
          if (xStart < width) {
            const uint32_t pageOffset = (y >> 3) * width;
            const uint8_t  u8g2Mask   = 1 << (y & 7);
            const uint8_t  bits       = ((width - xStart) < 8) ? (width - xStart) : 8;

            for (uint8_t bit = 0; bit < bits; bit++) {
              if (buf[pageOffset + xStart + bit] & u8g2Mask) {
                outByte |= (0x80 >> bit);
              }
            }
          }
          buffer[i] = outByte;
        }
      }

      return bytesToWrite;
    }
  );

  // Prevent browsers from caching live screen captures
  response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  request->send(response);
}

/*
 * Start-up configuration functions
 */

// Load the API keys from the file system (if they exist)
void loadApiKeys() {
  JsonDocument doc;

  if (LittleFS.exists("/apikeys.json")) {
    File file = LittleFS.open("/apikeys.json", "r");
    if (file) {
      DeserializationError error = deserializeJson(doc, file);
      if (!error) {
        JsonObject settings = doc.as<JsonObject>();

        if (settings["rdmDepKey"].is<const char*>()) {
          rdmDeparturesApiKey = settings["rdmDepKey"].as<String>();
        }

        if (settings["rdmSvcKey"].is<const char*>()) {
          rdmServiceApiKey = settings["rdmSvcKey"].as<String>();
        }

        if (settings["nrToken"].is<const char*>()) {
          strlcpy(nrToken, settings["nrToken"], sizeof(nrToken));
        }

        if (settings["owmToken"].is<const char*>()) {
          strlcpy(openWeatherMapApiKey, settings["owmToken"], sizeof(openWeatherMapApiKey));
        }

        if (settings["appKey"].is<const char*>()) {
          strlcpy(tflAppKey,settings["appKey"],sizeof(tflAppKey));
        }
        apiKeys = true;

      } else {
        // JSON deserialization failed - TODO
      }
      file.close();
    }
  }
}

void resetLocationIds() {
  strcpy(locationCode,"");
  railIsSet = false;
  tubeIsSet = false;
  busIsSet = false;
}

void saveFirmwareInfo() {
  String fw = "{\"fw\":\"B" + String(VERSION_MAJOR) + "." + String(VERSION_MINOR) + "-W" + String(WEBAPPVER_MAJOR) + "." + String(WEBAPPVER_MINOR) + "\"}";
  saveFile("/fw.json",fw);
}

// Write a default config file so that the Web GUI works initially (force Tube mode if no NR token)
void writeDefaultConfig() {
  String defaultConfig = "{\"crs\":\"\",\"station\":\"\",\"lat\":0,\"lon\":0,\"weather\":true,\"sleep\":false,\"showDate\":false,\"showBus\":false,\"update\":true,\"sleepStarts\":\"23:00\",\"sleepEnds\":\"08:00\",\"brightness\":20,\"fastRefresh\":true,\"tubeId\":\"\",\"tubeName\":\"\",\"mode\":" + String((!nrToken[0] && rdmDeparturesApiKey=="")?"1":"0") + "}";
  saveFile("/config.json",defaultConfig);
  resetLocationIds();
  saveFirmwareInfo();
}

bool pruneFromPhrase(char* input, const char* target) {
  // Find the first occurance of the target word or phrase
  char* pos = strstr(input,target);
  // If found, prune from here
  if (pos) {
      input[pos - input] = '\0';
      return true;
  }
  return false;
}

void loadSlot(JsonObjectConst slot, bool isDefault, boardModes requestedMode) {
  if (requestedMode == MODE_NEXTMODE) {
    switch (boardMode) {
      case MODE_RAIL:
        if (tubeIsSet) boardMode = MODE_TUBE;
        else if (busIsSet) boardMode = MODE_BUS;
        break;
      case MODE_TUBE:
        if (busIsSet) boardMode = MODE_BUS;
        else if (railIsSet) boardMode = MODE_RAIL;
        break;
      case MODE_BUS:
        if (railIsSet) boardMode = MODE_RAIL;
        else if (tubeIsSet) boardMode = MODE_TUBE;
        break;
    }
  } else {
    if (slot["mode"].is<int>()) boardMode = slot["mode"];
    else if (slot["tube"].is<bool>()) boardMode = slot["tube"] ? MODE_TUBE : MODE_RAIL; // handle legacy v1.x config
  }

  switch (boardMode) {
    case MODE_RAIL:
      if (slot["crs"].is<const char*>())              strlcpy(locationCode, slot["crs"], sizeof(locationCode));
      if (slot["platformFilter"].is<const char*>())   strlcpy(locationFilter, slot["platformFilter"], sizeof(locationFilter));
      if (slot["callingCrs"].is<const char*>())       strlcpy(callingCrsCode, slot["callingCrs"], sizeof(callingCrsCode));
      if (slot["callingStation"].is<const char*>())   strlcpy(callingStation, slot["callingStation"], sizeof(callingStation));
      if (slot["lat"].is<float>())                    locationLat = slot["lat"];
      if (slot["lon"].is<float>())                    locationLon = slot["lon"];
      break;

    case MODE_TUBE:
      if (slot["tubeId"].is<const char*>())     strlcpy(locationCode, slot["tubeId"], sizeof(locationCode));
      if (slot["lineid"].is<const char*>())     strlcpy(lineId, slot["lineid"], sizeof(lineId));
      if (slot["direction"].is<const char*>())  strlcpy(lineDirection, slot["direction"], sizeof(lineDirection));
      if (isDefault) {
        if (slot["tubeName"].is<const char*>()) strlcpy(locationName, slot["tubeName"], sizeof(locationName));
        if (slot["tubeLat"].is<float>())      locationLat = slot["tubeLat"];
        if (slot["tubeLon"].is<float>())      locationLon = slot["tubeLon"];
        pruneFromPhrase(locationName," Underground Station");
        pruneFromPhrase(locationName," DLR Station");
        pruneFromPhrase(locationName," (H&C Line)");
      } else {
        if (slot["name"].is<const char*>()) strlcpy(locationName, slot["name"], sizeof(locationName));
        if (slot["lat"].is<float>())          locationLat = slot["lat"];
        if (slot["lon"].is<float>())          locationLon = slot["lon"];
      }
      break;

    case MODE_BUS:
      if (slot["busId"].is<const char*>())      strlcpy(locationCode, slot["busId"], sizeof(locationCode));
      if (slot["busFilter"].is<const char*>())  strlcpy(locationFilter, slot["busFilter"], sizeof(locationFilter));
      if (isDefault) {
        if (slot["busName"].is<const char*>())    strlcpy(locationName, slot["busName"], sizeof(locationName));
        if (slot["busLat"].is<float>())           locationLat = slot["busLat"];
        if (slot["busLon"].is<float>())           locationLon = slot["busLon"];
      } else {
        if (slot["name"].is<const char*>())   strlcpy(locationName, slot["name"], sizeof(locationName));
        if (slot["lat"].is<float>())          locationLat = slot["lat"];
        if (slot["lon"].is<float>())          locationLon = slot["lon"];
      }
      break;

  }
}

// Load the configuration settings (if they exist, if not create a default set for the Web GUI page to read)
void loadConfig(bool coldBoot = false, boardModes requestedMode = MODE_LOADCONFIG) {
  JsonDocument doc;
  int h, m;

  // Set defaults
  strcpy(hostname,defaultHostname);
  strcpy(lineId,"all");
  strcpy(lineDirection,"");

  timezone = String(ukTimezone);
  resetLocationIds();

  schedulerActive = false;
  carouselActive = false;

  if (LittleFS.exists("/config.json")) {
    File file = LittleFS.open("/config.json", "r");
    if (file) {
      DeserializationError error = deserializeJson(doc, file);
      if (!error) {
        JsonObject settings = doc.as<JsonObject>();

        // Load common settings
        if (settings["crs"].is<const char*>() && strlen(settings["crs"])) railIsSet = true; else railIsSet = false;
        if (settings["tubeId"].is<const char*>() && strlen(settings["tubeId"])) tubeIsSet = true; else tubeIsSet = false;
        if (settings["busId"].is<const char*>() && strlen(settings["busId"])) busIsSet = true; else busIsSet = false;

        if (settings["hostname"].is<const char*>())   strlcpy(hostname, settings["hostname"], sizeof(hostname));
        if (settings["wsdlHost"].is<const char*>())   strlcpy(wsdlHost, settings["wsdlHost"], sizeof(wsdlHost));
        if (settings["wsdlAPI"].is<const char*>())    strlcpy(wsdlAPI, settings["wsdlAPI"], sizeof(wsdlAPI));
        if (settings["enableAudio"].is<bool>())       enableAudioAnnouncements = settings["enableAudio"];
        if (settings["enableAudioCalling"].is<bool>()) enableAudioCallingList = settings["enableAudioCalling"];
        if (settings["enableSecAnnouncements"].is<bool>()) enableSecAnnouncments = settings["enableSecAnnouncements"];
        if (settings["volume"].is<int>())             audioVolume = settings["volume"];
        if (settings["volumeNight"].is<int>())        audioVolumeNight = settings["volumeNight"];
        if (settings["voice"].is<int>())              voice = settings["voice"];
        if (settings["limitTalk"].is<int>())          limitTalk = settings["limitTalk"].as<int>() * 1000;
        if (settings["showDate"].is<bool>())          dateEnabled = settings["showDate"];
        if (settings["showBus"].is<bool>())           enableBus = settings["showBus"];
        if (settings["tallFont"].is<bool>())          useTallFont = settings["tallFont"];
        if (settings["showFullCalling"].is<bool>())   showFullCalling = settings["showFullCalling"];
        if (settings["showFullMsgs"].is<bool>())      showFullMsgs = settings["showFullMsgs"];
        if (settings["showFormation"].is<bool>())     showFormation = settings["showFormation"];
        if (settings["showClockNoServices"].is<bool>()) showClockNoServices = settings["showClockNoServices"];
        if (settings["sleep"].is<bool>())             sleepEnabled = settings["sleep"];
        if (settings["darkSleep"].is<bool>())         sleepClock = !settings["darkSleep"];
        if (settings["fastRefresh"].is<bool>())       apiRefreshRate = settings["fastRefresh"] ? FASTDATAUPDATEINTERVAL : DATAUPDATEINTERVAL;
        if (settings["weather"].is<bool>())           weatherEnabled = settings["weather"];
        if (settings["update"].is<bool>())            firmwareUpdates = settings["update"];
        if (settings["updateDaily"].is<bool>())       dailyUpdateCheck = settings["updateDaily"];
        if (settings["dayTime"].is<const char*>() && sscanf(settings["dayTime"], "%d:%d", &h, &m) == 2) dayTime = (h * 60) + m;
        if (settings["nightTime"].is<const char*>() && sscanf(settings["nightTime"], "%d:%d", &h, &m) == 2) nightTime = (h * 60) + m;
        if (settings["sleepStarts"].is<const char*>() && sscanf(settings["sleepStarts"], "%d:%d", &h, &m) == 2) sleepStarts = (h * 60) + m;
        else if (settings["sleepStarts"].is<int>()) sleepStarts = settings["sleepStarts"].as<int>() * 60;  // handle legacy setting
        if (settings["sleepEnds"].is<const char*>() && sscanf(settings["sleepEnds"], "%d:%d", &h, &m) == 2) sleepEnds = (h * 60) + m;
        else if (settings["sleepEnds"].is<int>()) sleepEnds = settings["sleepEnds"].as<int>() * 60;  // handle legacy setting
        if (settings["brightness"].is<int>())         brightness = settings["brightness"];
        if (settings["brightnessNight"].is<int>())    brightnessNight = settings["brightnessNight"];
        if (settings["longPressAction"].is<int>())    longPressAction = settings["longPressAction"];
        if (settings["doublePressAction"].is<int>())  doublePressAction = settings["doublePressAction"];
        if (settings["sleepUseBigClock"].is<bool>())  useNSEclockForSleep = (settings["sleepUseBigClock"] && sleepClock);

        if (settings["noScroll"].is<bool>())          noScrolling = settings["noScroll"];
        if (settings["flip"].is<bool>())              flipScreen = settings["flip"];
        if (settings["touch"].is<bool>())             touchEnabled = settings["touch"];
        if (settings["dataIcon"].is<bool>())          showDataIcon = settings["dataIcon"];
        if (settings["forceWakeTime"].is<int>())      stayAwakeSeconds = settings["forceWakeTime"];
        if (settings["TZ"].is<const char*>())         timezone = settings["TZ"].as<String>();
        if (settings["nrTimeOffset"].is<int>())       nrTimeOffset = settings["nrTimeOffset"];
        if (settings["hidePlatform"].is<bool>())      hidePlatform = settings["hidePlatform"];
        if (settings["hideOrdinals"].is<bool>())      hideOrdinals = settings["hideOrdinals"];
        if (settings["showCallingTimes"].is<bool>())  showCallingTimes = settings["showCallingTimes"];
        if (settings["showLastSeen"].is<bool>())      showLastSeen = settings["showLastSeen"];
        if (settings["maxRailServices"].is<int>())    maxRailServices = settings["maxRailServices"];
        if (settings["showTubeLocation"].is<bool>())  showTubeCurrentLocation = settings["showTubeLocation"];
        if (settings["showServiceMsgs"].is<bool>())   showServiceMsgs = settings["showServiceMsgs"];
        if (settings["optPass"].is<bool>())           usePassword = settings["optPass"];
        if (usePassword) {
          if (settings["loginName"].is<const char*>()) strlcpy(loginName, settings["loginName"], sizeof(loginName));
          if (settings["loginPass"].is<const char*>()) strlcpy(loginPass, settings["loginPass"], sizeof(loginPass));
        }

        if (settings["enableScheduler"].is<bool>())   enableScheduler = settings["enableScheduler"];
        if (settings["enableCarousel"].is<bool>())    enableCarousel = settings["enableCarousel"];

        if (settings["rssUrl"].is<const char*>())     rssURL = settings["rssUrl"].as<String>();
        if (settings["rssName"].is<const char*>())    rssName = settings["rssName"].as<String>();
        if (rssURL != "") rssEnabled = true; else rssEnabled = false;
        if (settings["rssPriority"].is<bool>())       rssPriority = settings["rssPriority"];

        if (requestedMode != MODE_NEXTMODE) {
          if (settings["mode"].is<int>())             boardMode = settings["mode"];
          else if (settings["tube"].is<bool>())       boardMode = settings["tube"] ? MODE_TUBE : MODE_RAIL; // handle legacy v1.x config
        }

        if (settings["dataSource"].is<int>())         useRDMclient = (settings["dataSource"]?1:0);
        // validate the data source against which api keys are available
        if (nrToken[0] && rdmDeparturesApiKey=="") useRDMclient = false;
        else if (!nrToken[0] && rdmDeparturesApiKey!="") useRDMclient = true;

        if (coldBoot) {
          // Just load base parameters at boot, clock not set yet so exit
          file.close();
          return;
        }

        // Work out what board mode we're in
        JsonArray scheduler = settings["scheduler"].as<JsonArray>();
        JsonArray carousel = settings["carousel"].as<JsonArray>();

        if (enableScheduler && !scheduler.isNull() && scheduler.size() > 0 && (requestedMode==MODE_LOADCONFIG || requestedMode==MODE_NEXTSCHEDULE)) {
          if (requestedMode == MODE_LOADCONFIG) {
            int currentMins = getTimeInMinutes();
            int activeIndex = -1;

            // Iterate through the sorted schedule to find the last entry that has already started
            for (int i = 0; i < scheduler.size(); i++) {
              const char* timeStr = scheduler[i]["time"];
              if (timeStr) {
                if (sscanf(timeStr, "%d:%d", &h, &m) == 2) {
                  int entryMins = h * 60 + m;
                  if (entryMins <= currentMins) {
                    activeIndex = i;
                  } else {
                    // Since the array is chronologically sorted, the first entry strictly
                    // greater than the current time implies we've passed the active one.
                    break;
                  }
                }
              }
            }

            // If activeIndex is still -1, it means the current time is before the first entry
            // of the day. Because of midnight wrap-around, the active entry is the LAST entry
            // from the previous day.
            if (activeIndex == -1) {
              activeIndex = scheduler.size() - 1;
            }

            // Save the active entry index (for touch)
            currentScheduleSlot = activeIndex;
            numScheduleSlots = scheduler.size();

            // The next entry simply follows the active one, wrapping back to 0 at the end of the array
            int nextIndex = (activeIndex + 1) % scheduler.size();

            JsonObject currentSchedule = scheduler[activeIndex];
            loadSlot(currentSchedule,false,requestedMode);
            schedulerActive = true;

            // Save the time of the active entry
            const char* timeStrActive = scheduler[activeIndex]["time"];
            if (timeStrActive) {
              if (sscanf(timeStrActive, "%d:%d", &h, &m) == 2) {
                activeSlotEventTime = h * 60 + m; // The time (in minutes) of the active event
              }
            }

            // Save the time of the next entry (for the loop scheduler)
            const char* timeStr = scheduler[nextIndex]["time"];
            if (timeStr) {
              if (sscanf(timeStr, "%d:%d", &h, &m) == 2) {
                nextSlotEventTime = h * 60 + m; // The time (in minutes) of the next change
              }
            }
          } else {
            // Push on to the next schedule slot via touch
            currentScheduleSlot = (currentScheduleSlot + 1) % numScheduleSlots;
            JsonObject currentSchedule = scheduler[currentScheduleSlot];
            loadSlot(currentSchedule,false,requestedMode);
            schedulerActive = true;
          }
        } else if (enableCarousel && !carousel.isNull() && carousel.size() > 0 && requestedMode == MODE_LOADCONFIG) {
          numCarouselSlots = carousel.size();
          if (currentCarouselSlot >= numCarouselSlots) currentCarouselSlot = 0;
          JsonObject currentCarousel = carousel[currentCarouselSlot];
          loadSlot(currentCarousel,false,requestedMode);
          carouselActive = true;

          // Work out when the next change occurs
          activeSlotEventTime = getTimeInMinutes();
          if (currentCarousel["duration"].is<int>()) nextSlotEventTime = currentCarousel["duration"];
          nextSlotEventTime = (activeSlotEventTime + nextSlotEventTime) % 1440;

        } else {
          // Plain board mode as defined by the user
          loadSlot(settings,true,requestedMode);
        }
      } else {
        // JSON deserialization failed - TODO
      }
      file.close();
    }
  } else if (apiKeys) writeDefaultConfig();
}

void buildRssMessage() {
  if (rss.numRssTitles>0) {
    sprintf(rssMessage,"%s: %s",rssName.c_str(),rss.rssTitle[0]);
    for (int i=1;i<rss.numRssTitles;i++) {
      if (strlen(rssMessage) + strlen(rss.rssTitle[i]) + 1 < MAXMESSAGESIZE) {
        strcat(rssMessage,"\x90");
        strcat(rssMessage,rss.rssTitle[i]);
      } else {
        break;
      }
    }
  } else {
    rssMessage[0] = '\0';
  }
}

void updateRssFeed() {
  if (lastRssUpdateResult=rss.loadFeed(rssURL); lastRssUpdateResult == UPD_SUCCESS) {
    nextRssUpdate = millis() + RSSUPDATEINTERVAL; // update every ten minutes
    buildRssMessage();
  }
  else nextRssUpdate = millis() + (RSSUPDATEINTERVAL/2); // Failed so try again in 5 minutes
}

// Update the current weather message if weather updates are enabled and we have a lat/lon for the selected location
void updateCurrentWeather(float latitude, float longitude) {
  nextWeatherUpdate = millis() + WEATHERUPDATEINTERVAL;
  if (!latitude || !longitude) return; // No location co-ordinates
  weatherMsg[0]='\0';
  lastWeatherUpdateResult = currentWeather.updateWeather(openWeatherMapApiKey, latitude, longitude);
  if (lastWeatherUpdateResult == UPD_SUCCESS) strlcpy(weatherMsg,currentWeather.currentWeatherMessage,MAXWEATHERSIZE);
}

void checkWeatherUpdate(float prevLat, float prevLon) {
  if (weatherEnabled && (prevLat!=locationLat || prevLon!=locationLon)) {
    prevProgressBarPosition = 114;
    progressBar("Getting weather conditions",60);
    updateCurrentWeather(locationLat,locationLon);
  }
}

// Soft reset/reload the board.
void softResetBoard(boardModes requestedMode) {
  boardModes previousMode = boardMode;
  String prevRssUrl = rssURL;
  float prevLat = locationLat;
  float prevLon = locationLon;
  bool prevWeatherEnabled = weatherEnabled;

  // Reload the settings
  loadConfig(false,requestedMode);
  if (flipScreen) u8g2.setFlipMode(1); else u8g2.setFlipMode(0);
  if (timezone!="") {
    setenv("TZ",timezone.c_str(),1);
  } else {
    setenv("TZ",ukTimezone,1);
  }
  tzset();

  if (audioInitialised && enableAudioAnnouncements) {
    // Clear the audio queue
    xQueueReset(audioQueue);
  }

  u8g2.clearBuffer();
  drawStartupHeading();
  if (requestedMode==MODE_NEXTMODE) centreText("Switching modes...",53);
  u8g2.updateDisplay();

  // Force an update asap
  nextDataUpdate = 0;
  nextWeatherUpdate = millis()+60000; // Ensure the weather is updated after the data feed
  nextRssUpdate += 30000;
  isScrollingService = false;
  isScrollingStops = false;
  isScrollingPrimary = false;
  noServiceClockIsActive = false;
  isSleeping = false;
  forcedSleep = false;
  firstLoad = true;
  noDataLoaded = true;
  viaTimer = 0;
  timer = 0;
  serviceTimer = 0;
  prevProgressBarPosition = 133;
  startupProgressPercent = 70;
  currentMessage = 0;
  prevMessage = 0;
  prevScrollStopsLength = 0;
  isShowingVia = false;
  line3Service = 0;
  prevService = 0;
  fetchComplete = false;
  currentServiceId[0] = '\0';
  nextSchedulerCheck = millis()+10000;
  if (!weatherEnabled) weatherMsg[0] = '\0';
  else if (!prevWeatherEnabled) {
    // force a weather update, even if the location hasn't changed
    prevLat = 0;
    prevLon = 0;
  }

  if (rssEnabled && prevRssUrl != rssURL) {
    rssMessage[0] = '\0';
    if (boardMode == MODE_RAIL || boardMode == MODE_TUBE) {
      prevProgressBarPosition = 95;
      progressBar("Updating RSS headlines feed",50);
      updateRssFeed();
    }
  } else if (rssEnabled && previousMode != boardMode && boardMode != MODE_BUS) {
    buildRssMessage();
  }

  switch (boardMode) {
    case MODE_RAIL:
      checkWeatherUpdate(prevLat,prevLon);
      // Create a cleaned platform filter (if any)
      rdmRailData.cleanFilter(locationFilter,locationCleanFilter,sizeof(locationFilter));
      progressBar("Initialising National Rail interface",70);
      if (!useRDMclient) {
        // Using legacy XML client
        int res = darwinRailData.init(wsdlHost, wsdlAPI);
        if (res != UPD_SUCCESS) {
          showWsdlFailureScreen();
          while (true) { delay(1);}
        }
      }
      break;

    case MODE_TUBE:
      checkWeatherUpdate(prevLat,prevLon);
      progressBar("Initialising TfL interface",70);
      break;

    case MODE_BUS:
      checkWeatherUpdate(prevLat,prevLon);
      progressBar("Initialising BusTimes interface",70);
      // Create a cleaned filter
      busdata.cleanFilter(locationFilter,locationCleanFilter,sizeof(locationFilter));
      break;
  }
  station.numServices=0;
  messages.numMessages=0;
}

// Handle switching to next board mode or carousel/scheduler slot (touch sensor)
void switchToNextMode() {
  if ((carouselActive && numCarouselSlots<2) || (schedulerActive && numScheduleSlots<2)) return;  // Nothing to switch to

  if (fetchInProgress) {
    // Wait for the background fetch to finish before we soft reset
    showSwitchScreen();
    while (fetchInProgress) delay(50);
  }

  if (carouselActive) {
    currentCarouselSlot = (currentCarouselSlot + 1) % numCarouselSlots;
    softResetBoard(MODE_LOADCONFIG);
  }
  else if (schedulerActive) softResetBoard(MODE_NEXTSCHEDULE);
  else if (railIsSet+tubeIsSet+busIsSet > 1) softResetBoard(MODE_NEXTMODE); // Check there's at least two configured modes
}

// WiFiManager callback, entered config mode
void wmConfigModeCallback (WiFiManager *myWiFiManager) {
  showSetupScreen();
  wifiConfigured = true;
}

/*
 * Firmware / Web GUI Update functions
*/
bool isFirmwareUpdateAvailable() {
  int releaseMajor = ghUpdate.releaseId.substring(1,ghUpdate.releaseId.indexOf(".")).toInt();
  int releaseMinor = ghUpdate.releaseId.substring(ghUpdate.releaseId.indexOf(".")+1,ghUpdate.releaseId.indexOf("-")).toInt();
  if (VERSION_MAJOR > releaseMajor) return false;
  if ((VERSION_MAJOR == releaseMajor) && (VERSION_MINOR >= releaseMinor)) return false;
  return true;
}

// Callback function for displaying firmware update progress
void update_progress(int cur, int total) {
  int percent = ((cur * 100)/total);
  showFirmwareUpdateProgress(percent);
}

// Attempts to install newer firmware if available
bool checkForFirmwareUpdate() {
  bool result = true;

  if (!isFirmwareUpdateAvailable()) return result;

  // Check that we found the firmware.bin file in the release assets
  if (ghUpdate.firmwareURL.length()==0) return result;

  showFirmwareUpdateWarningScreen(ghUpdate.releaseDescription.c_str());
  u8g2.clearDisplay();
  prevProgressBarPosition=0;
  showFirmwareUpdateProgress(0);  // So we don't have a blank screen
  WiFiClientSecure client;
  client.setInsecure();
  httpUpdate.onProgress(update_progress);
  httpUpdate.rebootOnUpdate(false); // Don't auto reboot, we'll handle it

  HTTPUpdateResult ret = httpUpdate.handleUpdate(client, ghUpdate.firmwareURL);
  const char* msgTitle = "Firmware Update";
  switch (ret) {
    case HTTP_UPDATE_FAILED:
      char msg[60];
      sprintf(msg,"The update failed with error %d.",httpUpdate.getLastError());
      result=false;
      for (int i=20;i>=0;i--) {
        showUpdateCompleteScreen(msgTitle,msg,httpUpdate.getLastErrorString().c_str(),"",i,false);
        delay(1000);
      }
      break;

    case HTTP_UPDATE_NO_UPDATES:
      for (int i=10;i>=0;i--) {
        showUpdateCompleteScreen(msgTitle,"","No firmware updates were available.","",i,false);
        delay(1000);
      }
      break;

    case HTTP_UPDATE_OK:
      for (int i=20;i>=0;i--) {
        showUpdateCompleteScreen(msgTitle,"The firmware update has completed successfully.","For more information visit the URL below:","github.com/gadec-uk/departures-board/releases",i,true);
        delay(1000);
      }
      ESP.restart();
      break;
  }
  u8g2.clearDisplay();
  drawStartupHeading();
  u8g2.sendBuffer();
  return result;
}

/*
 * Station Board functions - pulling updates and animating the Departures Board main display
 */
// Draw the secondary service line
void drawServiceLine(int line, int y, bool showVia = false) {
  char clipDestination[MAXLOCATIONSIZE+5];
  char ordinal[5];
  char plat[9];
  int destPos;

  switch (line) {
    case 0:
      strcpy(ordinal,"1st ");
      break;
    case 1:
      strcpy(ordinal,"2nd ");
      break;
    case 2:
      strcpy(ordinal,"3rd ");
      break;
    default:
      sprintf(ordinal,"%dth ",line+1);
      break;
  }

  u8g2.setFont(NatRailSmall9);
  blankArea(0,y,256,9);

  if (line<station.numServices) {
    if (hideOrdinals) {
      destPos = u8g2.drawStr(0,y-1,station.service[line].sTime) + 6;
    } else {
      u8g2.drawStr(0,y-1,ordinal);
      destPos = u8g2.drawStr(21,y-1,station.service[line].sTime) + 25;
    }
    char etd[16];
    if (isDigit(station.service[line].etd[0])) sprintf(etd,"Exp %s",station.service[line].etd);
    else strcpy(etd,station.service[line].etd);
    int etdWidth = getStringWidth(etd) + (etd[strlen(etd)-1]=='1'?1:0);
    u8g2.drawStr(SCREEN_WIDTH - etdWidth,y-1,etd);
    int spaceAvailable = SCREEN_WIDTH - destPos - etdWidth - 6;

    if (station.platformAvailable && !hidePlatform && station.service[line].platform[0] && station.service[line].serviceType == TRAIN) {
      sprintf(plat,"Plat %.3s",station.service[line].platform);
      int platWidth = getStringWidth(plat) + (plat[strlen(plat)-1]=='1'?1:0);
      u8g2.drawStr(SCREEN_WIDTH - etdWidth - platWidth - 7,y-1,plat);
      spaceAvailable-=(platWidth+7);
    }
    // work out if we need to clip the destination
    if (showVia) strcpy(clipDestination,station.service[line].via);
    else {
      strcpy(clipDestination,station.service[line].destination);
      if (station.service[line].serviceType == BUS) strcat(clipDestination," \x86"); // Add bus icon
    }
    if (getStringWidth(clipDestination) > spaceAvailable) {
      while (getStringWidth(clipDestination) > spaceAvailable - 5) {
        clipDestination[strlen(clipDestination)-1] = '\0';
      }
      // check if there's a trailing space left
      if (clipDestination[strlen(clipDestination)-1] == ' ') clipDestination[strlen(clipDestination)-1] = '\0';
      strcat(clipDestination,"...");
    }
    u8g2.drawStr(destPos,y-1,clipDestination);
  } else {
    if (weatherMsg[0] && line==station.numServices) {
      // We're showing the weather
      centreText(weatherMsg,y-1);
    } else {
      // We're showing the mandatory attribution
      centreText(useRDMclient?rdgAttribution:nrAttributionn,y-1);
    }
  }
}

// Draw the primary service line
void drawPrimaryService(bool showVia) {

  if (!useTallFont) {
    drawServiceLine(0,LINE1+2,showVia);
    return;
  }

  int destPos;
  char clipDestination[MAXLOCATIONSIZE+5];
  char etd[16];
  char plat[9];

  u8g2.setFont(NatRailTall12);
  blankArea(0,LINE1,256,LINE2-LINE1);
  destPos = u8g2.drawStr(0,LINE1-1,station.service[0].sTime) + 6;
  if (isDigit(station.service[0].etd[0])) sprintf(etd,"Exp %s",station.service[0].etd);
  else strcpy(etd,station.service[0].etd);
  int etdWidth = getStringWidth(etd) + (etd[strlen(etd)-1]=='1'?1:0);
  u8g2.drawStr(SCREEN_WIDTH - etdWidth,LINE1-1,etd);
  int spaceAvailable = SCREEN_WIDTH - destPos - etdWidth - 6;

  if (station.platformAvailable && station.service[0].platform[0] && station.service[0].serviceType == TRAIN && !hidePlatform) {
    sprintf(plat,"Plat %.3s",station.service[0].platform);
    int platWidth = getStringWidth(plat) + (plat[strlen(plat)-1]=='1'?1:0);;
    u8g2.drawStr(SCREEN_WIDTH - etdWidth - platWidth - 7,LINE1-1,plat);
    spaceAvailable-=(platWidth+7);
  }

  if (showVia) strcpy(clipDestination,station.service[0].via);
  else {
    strcpy(clipDestination,station.service[0].destination);
    if (station.service[0].serviceType == BUS) strcat(clipDestination," ~");  // Add bus icon to destination
  }
  if (getStringWidth(clipDestination) > spaceAvailable) {
    while (getStringWidth(clipDestination) > (spaceAvailable - 8)) {
      clipDestination[strlen(clipDestination)-1] = '\0';
    }
    // check if there's a trailing space left
    if (clipDestination[strlen(clipDestination)-1] == ' ') clipDestination[strlen(clipDestination)-1] = '\0';
    strcat(clipDestination,"...");
  }
  u8g2.drawStr(destPos,LINE1-1,clipDestination);
  // Set font back to standard
  u8g2.setFont(NatRailSmall9);
}

// Draw the initial Departures Board
void drawStationBoard() {
  if (showClockNoServices && station.numServices == 0) {
    if (!noServiceClockIsActive) firstLoad = true;
    noServiceClockIsActive = true;
  } else {
    if (noServiceClockIsActive) firstLoad = true;
    noServiceClockIsActive = false;
  }
  numMessages=0;
  if (firstLoad) {
    // Clear the entire screen for the first load since boot up/wake from sleep
    u8g2.clearBuffer();
    configDayNight();
    firstLoad=false;
    line3Service = noScrolling ? 1 : 0;
  } else {
    // Clear the top two lines
    blankArea(0,LINE0,256,LINE2-1);
  }

  msgLine = LINE2;
  msgMargin = 0;
  msgWidth = SCREEN_WIDTH;

  if (!noServiceClockIsActive) {
    drawStationHeader(station.location,callingStation,locationFilter,nrTimeOffset);

    // Draw the primary service line
    isShowingVia=false;
    viaTimer=millis()+300000;  // effectively don't check for via
    if (station.numServices) {
      drawPrimaryService(false);
      if (station.service[0].via[0]) viaTimer=millis()+4000;
      if (station.service[0].isCancelled) {
        // This train is cancelled
        if (station.serviceMessage[0]) {
          strcpy(line2[0],station.serviceMessage);
          numMessages=1;
        }
      } else {
        // The train is not cancelled
        if (station.service[0].isDelayed && station.serviceMessage[0]) {
          // The train is delayed and there's a reason
          strcpy(line2[0],station.serviceMessage);
          numMessages++;
        }
        if (station.calling[0]) {
          // Add the calling stops message
          sprintf(line2[numMessages],"Calling at: %s",station.calling);
          numMessages++;
        }
        if (strcmp(station.origin, station.location)==0) {
          // Service originates at this station
          if (station.service[0].opco[0]) {
            sprintf(line2[numMessages],"This %s service starts here.",station.service[0].opco);
          } else {
            strcpy(line2[numMessages],"This service starts here.");
          }
          // Add the seating if available
          switch (station.service[0].classesAvailable) {
            case 1:
              strcat(line2[numMessages],firstClassSeating);
              break;
            case 2:
              strcat(line2[numMessages],standardClassSeating);
              break;
            case 3:
              strcat(line2[numMessages],dualClassSeating);
              break;
          }
          numMessages++;
        } else {
          // Service originates elsewhere
          strcpy(line2[numMessages],"");
          if (station.service[0].opco[0]) {
            if (station.origin[0]) {
              sprintf(line2[numMessages],"This is the %s service from %s.",station.service[0].opco,station.origin);
            } else {
              sprintf(line2[numMessages],"This is the %s service.",station.service[0].opco);
            }
          } else {
            if (station.origin[0]) {
              sprintf(line2[numMessages],"This service originated at %s.",station.origin);
            }
          }
          // Add the seating if available
          switch (station.service[0].classesAvailable) {
            case 1:
              strcat(line2[numMessages],firstClassSeating);
              break;
            case 2:
              strcat(line2[numMessages],standardClassSeating);
              break;
            case 3:
              strcat(line2[numMessages],dualClassSeating);
              break;
          }
          if (line2[numMessages][0]) numMessages++;
        }
        if (station.service[0].trainLength) {
          if (showFormation) {
            int p=0;
            line2[numMessages][p++] = '\xD7'; // Start of train
            if (station.coach[0].number[0]) {
              // Detailed formation data available
              for (int i=0;i<station.service[0].trainLength;++i) {
                line2[numMessages][p++] = '\xC7';
                for (int j=0;j<strlen(station.coach[i].number);++j) line2[numMessages][p++] = toupper(station.coach[i].number[j]) + 152;
                if (station.coach[i].data & 1) line2[numMessages][p++] = '\xD4'; // "1st"
                if (station.coach[i].data & 8) line2[numMessages][p++] = '\xD3'; // Wheelchair icon
                else if (station.coach[i].data & 4) line2[numMessages][p++] = '\xD5'; // Toilet icon
                line2[numMessages][p++] = '\xC7';
                if (i < station.service[0].trainLength-1) line2[numMessages][p++] = '\xD2';
              }
            } else {
              // Add the number of carriages
              for (int i=0;i<station.service[0].trainLength;++i) {
                line2[numMessages][p++] = '\xC7';
                line2[numMessages][p++] = '\xC7';
                line2[numMessages][p++] = '\xC7';
                if (i < station.service[0].trainLength-1) line2[numMessages][p++] = '\xD2';
              }
            }
            line2[numMessages][p++] = '\xC6';
            line2[numMessages][p] = '\0';
            numMessages++;
          } else {
            sprintf(line2[numMessages],"This train is formed of %d coaches.",station.service[0].trainLength);
            numMessages++;
          }
        }
      }

      if (noScrolling && station.numServices>1) {
        drawServiceLine(1,LINE2);
      }
    } else {
      blankArea(0,LINE2,256,LINE4-LINE2);
      u8g2.setFont(NatRailTall12);
      centreText("There are no scheduled services at this station.",LINE1-1);
    }
  } else {
    msgLine = LINE4;
    if (schedulerActive || carouselActive) {
      if (schedulerActive) {
        u8g2.drawStr(0,LINE4,"\x87");
        msgMargin = 11;
      } else if (carouselActive) {
        u8g2.drawStr(0,LINE4-1,"\x88");
        msgMargin = 12;
      }
      msgWidth = SCREEN_WIDTH - msgMargin;
    }
  }

  // Check if RSS should be inserted before nrcc messages
  if (rssEnabled && rssPriority && rssMessage[0]) {
    strcpy(line2[numMessages++],rssMessage);
  }

  // Add any nrcc messages
  for (int i=0;i<messages.numMessages;i++) {
    strcpy(line2[numMessages],messages.messages[i]);
    numMessages++;
  }

  // Check if RSS should be added after nrcc messages
  if (rssEnabled && !rssPriority && rssMessage[0]) {
    strcpy(line2[numMessages++],rssMessage);
  }

  // Setup for the first message to rollover to
  isScrollingStops=false;
  currentMessage=numMessages-1;

  u8g2.setFont(NatRailSmall9);
  u8g2.sendBuffer();
}

void updateRailDepartures() {
  if (useRDMclient) rdmRailData.loadDepartures(&station,&messages);
  else darwinRailData.loadDepartures(&station,&messages);
  lastDataLoadTime = millis();
  noDataLoaded = false;
  dataLoadSuccess++;
  dataLoadFailure=0;
  if (station.numServices > maxRailServices) station.numServices = maxRailServices;
}

void waitForFirstLoad() {
  // Wait for the first data load
  while (!fetchComplete) {
    delay(250);
    if (startupProgressPercent<95 && dataLoadFailure < MAX_IGNORED_ERRORS) {
      startupProgressPercent+=5;
      drawProgressBar(startupProgressPercent);
    }
  }
  if (dataLoadFailure < MAX_IGNORED_ERRORS) drawProgressBar(100);
}

/*
 *
 * London Underground Board
 *
 */

// Draw the TfL clock (if the time has changed)
bool drawCurrentTimeUG() {
  if (strcmp(displayedTime,currentTime)) {
    u8g2.setFont(UndergroundClock8);
    blankArea(99,ULINE4,58,8);
    u8g2.drawStr(99,ULINE4-1,currentTime);
    u8g2.updateDisplayArea(12,7,8,1);
    strcpy(displayedTime,currentTime);
    u8g2.setFont(Underground10);

    if (dateEnabled && timeinfo.tm_mday!=dateDay) {
      if (boardMode == MODE_TUBE) drawStationHeader(locationName,"","",0);
      else drawStationHeader(locationName,"",locationFilter,0);
      u8g2.sendBuffer();  // Just refresh on new date
      u8g2.setFont(Underground10);
    }
    return true;
  } else {
    return false;
  }
}

void updateArrivals() {
  tfldata.loadArrivals(&station,&messages);
  lastDataLoadTime = millis();
  noDataLoaded = false;
  dataLoadSuccess++;
  dataLoadFailure = 0;
}

void drawUndergroundService(int serviceId, int y, bool isShowingCurrentLocation = false) {
  char serviceData[4+MAXLOCATIONSIZE];
  int usedSpace = 4;

  u8g2.setFont(Underground10);
  blankArea(0,y,256,10);

  if (serviceId < station.numServices) {
    if (serviceId || (strcmp(station.origin,"At Platform") && station.service[0].timeToStation>10)) {
      if (station.service[serviceId].timeToStation <= 40) {
        usedSpace += u8g2.drawStr(SCREEN_WIDTH-19,y-1,"Due");
      } else {
        int mins = (station.service[serviceId].timeToStation + 30) / 60; // Round to nearest minute
        sprintf(serviceData,"%d",mins);
        if (mins==1) u8g2.drawStr(SCREEN_WIDTH-22,y-1,"min"); else u8g2.drawStr(SCREEN_WIDTH-22,y-1,"mins");
        usedSpace += u8g2.drawStr(SCREEN_WIDTH-27-(strlen(serviceData)*7),y-1,serviceData) + 22;
      }
    }

    if (isShowingCurrentLocation) sprintf(serviceData,"%d %s",serviceId+1,station.origin);
    else sprintf(serviceData,"%d %s",serviceId+1,station.service[serviceId].destination);
    if (getStringWidth(serviceData) > SCREEN_WIDTH-usedSpace) {
      while (getStringWidth(serviceData) > SCREEN_WIDTH-usedSpace-6) {
        serviceData[strlen(serviceData)-1] = '\0';
      }
      if (serviceData[strlen(serviceData)-1] == ' ') serviceData[strlen(serviceData)-1] = '\0'; // remove any trailing space
      strcat(serviceData,"\x81");
    }
    u8g2.drawStr(0,y-1,serviceData);
  }
}

// Draw/update the Underground Arrivals Board
void drawUndergroundBoard() {
  if (line3Service==0) line3Service=1;
  attributionScrolled=false;
  if (firstLoad) {
    // Clear the entire screen for the first load since boot up/wake from sleep
    u8g2.clearBuffer();
    configDayNight();
    firstLoad=false;
  } else {
      // Clear the top three lines
      blankArea(0,ULINE0,256,ULINE3-1);
  }
  drawStationHeader(locationName,"","",0);

  if (station.boardChanged) {
    isShowingVia = false;
    if (station.origin[0]) viaTimer=millis()+6000; else viaTimer=millis()+300000;
    // prepare to scroll up primary services
    scrollPrimaryYpos = 11;
    isScrollingPrimary = true;
    // reset line3
    line3Service = 99;
    prevScrollStopsLength = 0;
    currentMessage=99;
    blankArea(0,ULINE3,256,11);
    serviceTimer=0;
  } else {
    // Draw the primary service line(s)
    if (station.numServices) {
      drawUndergroundService(0,ULINE1);
      if (station.numServices>1) drawUndergroundService(1,ULINE2);
    } else {
      u8g2.setFont(Underground10);
      centreText("There are no scheduled arrivals at this station.",ULINE1-1);
    }
  }

  numMessages = 0;

  // Add weather message if enabled and available
  if (weatherEnabled && weatherMsg[0]) {
    strcpy(line2[numMessages],weatherMsg);
    numMessages++;
  }

  // Check if RSS should be inserted before TfL messages
  if (rssEnabled && rssPriority && rssMessage[0] && !noScrolling) {
    strcpy(line2[numMessages],rssMessage);
    numMessages++;
  }

  // Add any TfL messages
  for (int i=0;i<messages.numMessages;i++) {
    strcpy(line2[numMessages],messages.messages[i]);
    numMessages++;
  }

  // Check if RSS should be added after TfL messages
  if (rssEnabled && !rssPriority && rssMessage[0] && !noScrolling) {
    strcpy(line2[numMessages],rssMessage);
    numMessages++;
  }

  u8g2.sendBuffer();
}

/*
 *
 * Bus Departures Board
 *
 */
void drawBusService(int serviceId, int y, int destPos) {
  char clipDestination[MAXLOCATIONSIZE];
  char etd[16];

  if (serviceId < station.numServices) {
    u8g2.setFont(NatRailSmall9);
    blankArea(0,y,256,9);

    u8g2.drawStr(0,y-1,station.service[serviceId].via);
    int etdWidth = 25;
    if (isDigit(station.service[serviceId].etd[0])) {
      sprintf(etd,"Exp %s",station.service[serviceId].etd);
      etdWidth = 47;
    } else strcpy(etd,station.service[serviceId].sTime);
    u8g2.drawStr(SCREEN_WIDTH - etdWidth,y-1,etd);

    // work out if we need to clip the destination
    strcpy(clipDestination,station.service[serviceId].destination);
    int spaceAvailable = SCREEN_WIDTH - destPos - etdWidth - 6;
    if (getStringWidth(clipDestination) > spaceAvailable) {
      while (getStringWidth(clipDestination) > spaceAvailable - 17) {
        clipDestination[strlen(clipDestination)-1] = '\0';
      }
      // check if there's a trailing space left
      if (clipDestination[strlen(clipDestination)-1] == ' ') clipDestination[strlen(clipDestination)-1] = '\0';
      strcat(clipDestination,"...");
    }
    u8g2.drawStr(destPos,y-1,clipDestination);
  }
}

// Draw/update the Bus Departures Board
void drawBusDeparturesBoard() {

  if (line3Service==0) line3Service=1;
  if (firstLoad) {
    // Clear the entire screen for the first load since boot up/wake from sleep
    u8g2.clearBuffer();
    configDayNight();
    firstLoad=false;
  } else {
      // Clear the top three lines
      blankArea(0,ULINE0,256,ULINE3-1);
  }
  drawStationHeader(locationName,"",locationFilter,0);

  if (station.boardChanged) {
    // prepare to scroll up primary services
    scrollPrimaryYpos = 11;
    isScrollingPrimary = true;
    // reset line3
    if (station.numServices>2) {
      line3Service=2;
    } else {
      line3Service=99;
    }
    currentMessage = -1;
    blankArea(0,ULINE3,256,11);
    serviceTimer=0;
  } else {
    // Draw the primary service line(s)
    if (station.numServices) {
      drawBusService(0,ULINE1,busDestX);
      if (station.numServices>1) drawBusService(1,ULINE2,busDestX);
    } else {
      u8g2.setFont(NatRailSmall9);
      centreText("There are no scheduled services at this stop.",ULINE1-1);
    }
  }
  u8g2.sendBuffer();
}

void updateBusDepartures() {
  busdata.loadDepartures(&station);
  lastDataLoadTime = millis();
  noDataLoaded = false;
  dataLoadSuccess++;
  dataLoadFailure = 0;
  // Work out the max column size for service numbers
  busDestX=0;
  u8g2.setFont(NatRailSmall9);
  for (int i=0;i<station.numServices;i++) {
    int svcWidth = getStringWidth(station.service[i].via);
    busDestX = (busDestX > svcWidth) ? busDestX : svcWidth;
  }
  busDestX+=5;
  if (weatherEnabled && weatherMsg[0]) {
    strcpy(line2[0],weatherMsg);
    strcpy(line2[1],btAttribution);
    messages.numMessages=2;
  } else{
    strcpy(line2[0],btAttribution);
    messages.numMessages=1;
  }
}

/*
 * Web GUI functions
 */

// Helper function for returning text status messages
void sendResponse(int code, String msg, AsyncWebServerRequest *request) {
  request->send(code,contentTypeText,msg);
}

// Return the correct MIME type for a file name
String getContentType(String filename) {
  if (filename.endsWith(".htm")) {
    return "text/html";
  } else if (filename.endsWith(".html")) {
    return "text/html";
  } else if (filename.endsWith(".css")) {
    return "text/css";
  } else if (filename.endsWith(".js")) {
    return "application/javascript";
  } else if (filename.endsWith(".png")) {
    return "image/png";
  } else if (filename.endsWith(".gif")) {
    return "image/gif";
  } else if (filename.endsWith(".jpg")) {
    return "image/jpeg";
  } else if (filename.endsWith(".ico")) {
    return "image/x-icon";
  } else if (filename.endsWith(".xml")) {
    return "text/xml";
  } else if (filename.endsWith(".pdf")) {
    return "application/x-pdf";
  } else if (filename.endsWith(".zip")) {
    return "application/x-zip";
  } else if (filename.endsWith(".json")) {
    return "application/json";
  } else if (filename.endsWith(".gz")) {
    return "application/x-gzip";
  } else if (filename.endsWith(".svg")) {
    return "image/svg+xml";
  } else if (filename.endsWith(".webp")) {
    return "image/webp";
  } else if (filename.endsWith(".bmp")) {
    return "image/bmp";
  }
  return "text/html";
}

// Stream a file from the file system
bool handleStreamFile(String filename, AsyncWebServerRequest *request, bool isGzip = false) {
  if (LittleFS.exists(filename)) {
    String contentType = getContentType(filename);
    AsyncWebServerResponse *response = request->beginResponse(LittleFS, filename, contentType);
    if (isGzip) {
      response->addHeader("Content-Encoding", "gzip");
    }
    request->send(response);
    return true;
  } else return false;
}

// Stream a file stored in flash (default graphics are now included in the firmware image)
void handleStreamFlashFile(String filename, const uint8_t *filedata, size_t contentLength, AsyncWebServerRequest *request) {
  String contentType = getContentType(filename);
  AsyncWebServerResponse *response = request->beginResponse(200, contentType, filedata, contentLength);
  response->addHeader("Cache-Control", "public,max-age=3600,s-maxage=3600");
  request->send(response);
}

void handleStreamGzipFlashFile(String filename, const uint8_t *filedata, size_t contentLength, AsyncWebServerRequest *request) {
  String contentType = getContentType(filename);
  AsyncWebServerResponse *response = request->beginResponse(200, contentType, filedata, contentLength);
  response->addHeader("Content-Encoding", "gzip");
  request->send(response);
}

/*
 * Expose the file system via the Web GUI with some basic functions for directory browsing, file reading and deletion.
 */

// Return storage information
String getFSInfo() {
  char info[80];
  snprintf(info, sizeof(info), "Total: %u bytes, Used: %u bytes", (unsigned)LittleFS.totalBytes(), (unsigned)LittleFS.usedBytes());
  return String(info);
}

// Return JSON directory listing for the root directory
void handleDirJson(AsyncWebServerRequest *request) {
  if (!ensureAuthenticated(request)) return;

  File root = LittleFS.open("/");
  if (!root) {
    request->send(500, "application/json", "{\"error\":\"Failed to open directory\"}");
    return;
  }

  JsonDocument doc;
  doc["totalBytes"] = LittleFS.totalBytes();
  doc["usedBytes"] = LittleFS.usedBytes();
  JsonArray files = doc["files"].to<JsonArray>();

  File file = root.openNextFile();
  while (file) {
    if (!file.isDirectory()) {
      JsonObject item = files.add<JsonObject>();
      String name = String(file.name());
      if (name.startsWith("/")) name.remove(0, 1);
      item["name"] = name;
      item["path"] = String(file.path());
      item["size"] = file.size();
    }
    file = root.openNextFile();
  }

  String json;
  serializeJson(doc, json);
  request->send(200, "application/json", json);
}

// Delete a file from LittleFS and return JSON status
void handleDeleteJson(AsyncWebServerRequest *request) {
  if (!ensureAuthenticated(request)) return;

  if (!request->hasParam("f")) {
    request->send(400, "application/json", "{\"ok\":false,\"error\":\"Missing file parameter\"}");
    return;
  }

  String filename = request->getParam("f")->value();
  if (!filename.startsWith("/")) filename = "/" + filename;

  if (!LittleFS.exists(filename)) {
    request->send(404, "application/json", "{\"ok\":false,\"error\":\"File not found\"}");
    return;
  }

  if (LittleFS.remove(filename)) {
    request->send(200, "application/json", "{\"ok\":true}");
  } else {
    request->send(500, "application/json", "{\"ok\":false,\"error\":\"Failed to delete file\"}");
  }
}

// Format the file system
void handleFormatFFS(AsyncWebServerRequest *request) {
  String message;

  if (LittleFS.format()) {
    message="File System was successfully formatted\n\n";
    message+=getFSInfo();
  } else message="File System could not be formatted!";
  sendResponse(200,message,request);
}

/*
 * Web GUI handlers
 */

// Fallback function for browser requests
void handleNotFound(AsyncWebServerRequest *request) {
  if ((LittleFS.exists(request->url())) && (request->method() == AsyncWebRequestMethod::HTTP_GET)) handleStreamFile(request->url(),request);
  else if (request->url() == "/keys.htm") handleStreamGzipFlashFile(request->url(), keyshtm, sizeof(keyshtm),request);
  else if (request->url() == "/index.htm") handleStreamGzipFlashFile(request->url(), indexhtm, sizeof(indexhtm),request);
  else if (request->url() == "/editrss.htm") handleStreamGzipFlashFile(request->url(), editrsshtm, sizeof(editrsshtm),request);
  else if (request->url() == "/nrelogo.webp") handleStreamFlashFile(request->url(), nrelogo, sizeof(nrelogo),request);
  else if (request->url() == "/rdglogo.webp") handleStreamFlashFile(request->url(), rdglogo, sizeof(nrelogo),request);
  else if (request->url() == "/tfllogo.webp") handleStreamFlashFile(request->url(), tfllogo, sizeof(tfllogo),request);
  else if (request->url() == "/btlogo.webp") handleStreamFlashFile(request->url(), btlogo, sizeof(btlogo),request);
  else if (request->url() == "/tube.webp") handleStreamFlashFile(request->url(), tubeicon, sizeof(tubeicon),request);
  else if (request->url() == "/nr.webp") handleStreamFlashFile(request->url(), nricon, sizeof(nricon),request);
  else if (request->url() == "/ibus.webp") handleStreamFlashFile(request->url(), ibus, sizeof(ibus),request);
  else if (request->url() == "/irail.webp") handleStreamFlashFile(request->url(), irail, sizeof(irail),request);
  else if (request->url() == "/itube.webp") handleStreamFlashFile(request->url(), itube, sizeof(itube),request);
  else if (request->url() == "/favicon.png") handleStreamFlashFile(request->url(), faviconpng, sizeof(faviconpng),request);
  else if (request->url() == "/rss.json") handleStreamGzipFlashFile(request->url(), rssjson, sizeof(rssjson),request);
  else sendResponse(404,"Not Found",request);
}

String getResultCodeText(int resultCode) {
  switch (resultCode) {
    case UPD_SUCCESS:
      return "SUCCESS";
      break;
    case UPD_NO_CHANGE:
      return "SUCCESS (NO CHANGES)";
      break;
    case UPD_SEC_CHANGE:
      return "SUCCESS (SECONDARY CHANGES)";
      break;
    case UPD_DATA_ERROR:
      return "DATA ERROR";
      break;
    case UPD_UNAUTHORISED:
      return "UNAUTHORISED";
      break;
    case UPD_HTTP_ERROR:
      return "HTTP ERROR";
      break;
    case UPD_INCOMPLETE:
      return "INCOMPLETE DATA RECEIVED";
      break;
    case UPD_NO_RESPONSE:
      return "NO RESPONSE FROM SERVER";
      break;
    case UPD_TIMEOUT:
      return "TIMEOUT WAITING FOR SERVER";
      break;
    default:
      return "OTHER ERROR";
      break;
  }
}

// Send some useful system & station information to the browser
void handleInfo(AsyncWebServerRequest *request) {
  unsigned long uptime = millis();
  char sysUptime[30];
  int days = uptime / msDay ;
  int hours = (uptime % msDay) / msHour;
  int minutes = ((uptime % msDay) % msHour) / msMin;

  sprintf(sysUptime,"%d days, %d hrs, %d min", days,hours,minutes);

  String message = "Free Heap: " + String(ESP.getFreeHeap()) + "\nMin Heap: " + String(ESP.getMinFreeHeap()) + "\nLargest free block: " + String(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)) + "\nHostname: " + String(hostname) + "\nFirmware version: v" + String(VERSION_MAJOR) + "." + String(VERSION_MINOR) + " " + getBuildTime() + "\nSystem uptime: " + String(sysUptime) + "\nFree LittleFS space: " + String(LittleFS.totalBytes() - LittleFS.usedBytes());
  message+="\nCore Plaform: " + String(ESP.getCoreVersion()) + "\nCPU speed: " + String(ESP.getCpuFreqMHz()) + "MHz\nCPU Temperature: " + String(temperatureRead()) + "\nWiFi network: " + String(WiFi.SSID()) + "\nWiFi signal strength: " + String(WiFi.RSSI()) + "dB";

  sprintf(sysUptime,"%02d:%02d:%02d %02d/%02d/%04d",timeinfo.tm_hour,timeinfo.tm_min,timeinfo.tm_sec,timeinfo.tm_mday,timeinfo.tm_mon+1,timeinfo.tm_year+1900);
  message+="\nSystem clock: " + String(sysUptime);
  if (ghUpdate.releaseId.length()) {
    message+="\nGithub: " + ghUpdate.releaseId;
  }
  message+="\nDFPlayer status: " + String(DFStatus) + " / " + String(DFError) + "\nLast tap: " + String(button.secsSinceLastTap()) + "s";

  if (schedulerActive) message+="\nScheduler active, next event at " + String(nextSlotEventTime);
  else if (carouselActive) message+="\nCarousel active, next event at " + String(nextSlotEventTime);

  message+="\nCurrent location code: " + String(locationCode) + "\nCurrent location name: " + String(locationName) + "\nSuccessful: " + String(dataLoadSuccess) + "\nFailures: " + String(dataLoadFailureTotal) + "\nTime since last data load: " + String((int)((millis()-lastDataLoadTime)/1000)) + " seconds";
  if (dataLoadFailureTotal) message+="\nTime since last failure: " + String((int)((millis()-lastLoadFailure)/1000)) + " seconds";
  message+="\nLast Result: ";
  switch (boardMode) {
    case MODE_RAIL:
      if (useRDMclient) message+="RDMClient: " + String(jsonKeyBuffer.lastResultMessage);
      else message+="darwinClient: " + String(jsonKeyBuffer.lastResultMessage);
      break;

    case MODE_TUBE:
      message+=String(jsonKeyBuffer.lastResultMessage);
      break;

    case MODE_BUS:
      message+=String(jsonKeyBuffer.lastResultMessage);
      break;
  }
  message+="\nUpdate result code: ";
  message+=getResultCodeText(lastUpdateResult);
  message+="\nServices: " + String(station.numServices) + "\nMessages: ";
  int nMsgs = messages.numMessages;
  if (boardMode == MODE_TUBE) nMsgs--;
  message+=String(nMsgs) + "\n";

  if (rssEnabled) {
    message+="Last RSS result: " + getResultCodeText(lastRssUpdateResult) + "\nNext RSS update: " + String(nextRssUpdate-millis()) + "ms\n\n";
  }

  if (weatherEnabled) {
    message+="Last weather result: " + getResultCodeText(lastWeatherUpdateResult) + "\nNext weather update: " + String(nextWeatherUpdate-millis()) + "ms";
  }
  sendResponse(200,message,request);
}

// Stream the index.htm page unless we're in first time setup and need the api keys
void handleRoot(AsyncWebServerRequest *request) {
  if (!apiKeys) {
    if (LittleFS.exists("/keys.htm")) handleStreamFile("/keys.htm",request); else handleStreamGzipFlashFile("/keys.htm",keyshtm,sizeof(keyshtm),request);
  } else {
    if (LittleFS.exists("/index_d.htm")) handleStreamFile("/index_d.htm",request,true); else handleStreamGzipFlashFile("/index.htm",indexhtm,sizeof(indexhtm),request);
  }
}

// Send the firmware version to the client (called from index.htm)
void handleFirmwareInfo(AsyncWebServerRequest *request) {
  String response = "{\"firmware\":\"B" + String(VERSION_MAJOR) + "." + String(VERSION_MINOR) + "-W" + String(WEBAPPVER_MAJOR) + "." + String(WEBAPPVER_MINOR) + "\",\n\"voices\":" + (audioInitialised?2:0) + "}";

  request->send(200,contentTypeJson,response);
}

// Force a reboot of the ESP32
void handleReboot(AsyncWebServerRequest *request) {
  sendResponse(200,"The Departures Board is restarting...",request);
  restartTimer.once(1, []() { ESP.restart(); });
}

// Erase the stored WiFiManager credentials
void handleEraseWiFi(AsyncWebServerRequest *request) {
  sendResponse(200,"Erasing stored WiFi settings.\n\nYou will need to connect to the \"Departures Board\" network and use WiFi Manager to reconfigure the settings.",request);
  restartTimer.once(1, []() { WiFiManager wm; wm.resetSettings(); ESP.restart();});
}

// "Factory reset" the app - delete WiFi, format file system and reboot
void handleFactoryReset(AsyncWebServerRequest *request) {
  sendResponse(200,"Factory reseting the Departures Board...",request);
  restartTimer.once(1, []() { WiFiManager wm; wm.resetSettings(); LittleFS.format(); ESP.restart();});
}

// Interactively change the brightness of the OLED panel (called from index.htm)
void handleBrightness(AsyncWebServerRequest *request) {
  if (request->hasParam("b")) {
    int level = request->getParam("b")->value().toInt();
    if (level>0 && level<256) {
      u8g2.setContrast(level);
      sendResponse(200,"OK",request);
      return;
    }
  }
  sendResponse(200,"invalid request",request);
}

// Web GUI has requested updates be installed
void handleOtaUpdate(AsyncWebServerRequest *request) {
  sendResponse(200,"Update initiated - check the Departure Board display for progress.",request);
  manualUpdateCheck = true;
}

void doManualOtaCheck() {
  u8g2.clearBuffer();
  u8g2.setFont(NatRailTall12);
  centreText("Getting latest firmware details from GitHub...",26);
  u8g2.sendBuffer();

  if (ghUpdate.getLatestRelease()==UPD_SUCCESS) {
    checkForFirmwareUpdate();
  } else {
    for (int i=15;i>=0;i--) {
      showUpdateCompleteScreen("Firmware Update Check Failed","Unable to retrieve latest release information.",jsonKeyBuffer.lastResultMessage,"",i,false);
      delay(1000);
    }
  }
  // Always restart
  ESP.restart();
}

// Endpoint for controlling sleep mode
void handleControl(AsyncWebServerRequest *request) {
  String resp = "{\"sleeping\":";
  if (request->hasParam("sleep")) {
    if (request->getParam("sleep")->value() == "1") forcedSleep=true; else forcedSleep=false;
  }
  if (request->hasParam("clock")) {
    if (request->getParam("clock")->value() == "1") sleepClock=true; else sleepClock=false;
  }
  if (request->hasParam("mute")) {
    if (audioInitialised && enableAudioAnnouncements) {
      if (request->getParam("mute")->value() == "1") {
        if (!audioMuted) {
          xQueueReset(audioQueue);
          addAudioToQueue(1,8); // "Audio Off"
          audioMuted = true;
          updateSystemIcons();
        } else audioMuted = true;
      } else {
        if (audioMuted) {
          addAudioToQueue(1,9);  // "Audio On"
          audioMuted = false;
          updateSystemIcons();
        } else audioMuted = false;
      }
    }
  }

  resp += (isSleeping || forcedSleep) ? "true":"false";
  resp += ",\"display\":";
  resp += (sleepClock || (!isSleeping && !forcedSleep)) ? "true":"false";
  if (audioInitialised) {
    resp += ",\"mute\":";
    resp += (audioMuted ? "true":"false");
  }
  resp += "}";
  request->send(200, contentTypeJson, resp);
}

void handleVolume(AsyncWebServerRequest *request) {
  if (request->hasParam("v") && audioInitialised && enableAudioAnnouncements) {
    int v = request->getParam("v")->value().toInt();
    if (v>=0 && v<=30) {
      // set the new volume
      mp3Player.setVolume(v);
      // Reset the queue
      xQueueReset(audioQueue);
      addAudioToQueue(1,27);  // "Volume level"
      addNumberToAudioQueue(v);
    }
  }
  request->send(200, contentTypeText, "OK");
}

void handleDftest(AsyncWebServerRequest *request) {
  char h[16];

  if (!testingDF && DfTestResults[0]==0) {
    for (int i=0;i<10;++i) DfTestResults[i]=0;
    testingDF = true;
  }

  String resp = "<h6>Audio Player Performance Test</h6>";
  for (int i=1;i<=DfTestResults[0];++i) {
    switch (i) {
      case 1:
        if (DfTestResults[1] == 2) resp += "Module reset OK in " + String(DfTestResults[2]) + "ms<br>";
        else if (DfTestResults[1] == -2)  {
          resp += "Module reset timed out, no hardware found.<br>";
          DfTestResults[0] = 0;
          testingDF = false;
        } else {
          sprintf(h,"[%02X]-[%04X]",-DfTestResults[1],mp3Player.getLastResult());
          resp += "Module reset failed " + String(h) + ". <b>Check SD Card</b><br>";
          DfTestResults[0] = 0;
          testingDF = false;
        }
        break;

      case 3:
        if (DfTestResults[3]>=0) resp += "Module reports firmware version <b>" + String(DfTestResults[3]) + "</b><br>";
        else resp += "Module did not return valid firmware version [" + String(DfTestResults[3]) + "]<br>";
        break;

      case 4:
        if (DfTestResults[4] == SPEECHPACK_VOICE_FILES) resp += "Module returns file count (" + String(DfTestResults[4]) + ") correctly";
        else if (DfTestResults[4] < 0) resp += "Module does not handle file count command [" + String(DfTestResults[4]) + "]";
        else resp += "Module reports " + String(DfTestResults[4]) + " files on card (expected " + String(SPEECHPACK_VOICE_FILES) + ").";
        resp += "<br><br>";
        break;

      case 5:
      case 6:
      case 7:
      case 8:
        if (DfTestResults[i]) resp += "Output delay for test #" + String(i-4) + " - " + String(DfTestResults[i]) + "ms<br>";
        break;
      case 9:
        testingDF = false;
        DfTestResults[0] = 0;
        int hiMs = 0;
        for (int j=5;j<9;++j) if (DfTestResults[j]>hiMs) hiMs = DfTestResults[j];
        if (hiMs==0) resp += "<b>Enable audio announcements</b> to rate module performance";
        else {
          String rating = "Poor";
          if (hiMs<400) rating = "Very Good";
          else if (hiMs<800) rating = "Good";
          else if (hiMs<1200) rating = "Average";
          resp += "<br>Audio module speed rating: <b>" + rating + "</b>";
        }
        break;
    }
  }

  if (testingDF) {
    resp += "<br>Please wait, testing continues...";
  } else {
    resp += "<br><br>Test complete.";
  }

  AsyncWebServerResponse *response = request->beginResponse(200, contentTypeText, resp);
  if (testingDF) response->addHeader("Refresh", "3; url=/dftest");

  request->send(response);
}

/*
 * External data functions - weather, stationpicker, firmware updates
 */

// Call the National Rail Station Picker (called from index.htm)
void handleStationPicker(AsyncWebServerRequest *request)
{
  if (!request->hasParam("q")) {
    sendResponse(400,"Missing Query",request);
    return;
  }

  String query = request->getParam("q")->value();
  if (query.length() <= 2) {
    sendResponse(400,"Query too short",request);
    return;
  }

  const char* host = "stationpicker.nationalrail.co.uk";
  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(4000);

  if (!client.connect(host, 443)) {
    sendResponse(408, "NR Connect Timeout",request);
    return;
  }

  client.print(String("GET /stationPicker/") + query + " HTTP/1.0\r\n"
               "Host: stationpicker.nationalrail.co.uk\r\n"
               "Referer: https://www.nationalrail.co.uk\r\n"
               "Origin: https://www.nationalrail.co.uk\r\n"
               "Connection: close\r\n\r\n");

  int requestTimer = 0;
  while (!client.available() && requestTimer<1000) {
    requestTimer++;
    delay(1);
  }

  if (!client.available()) {
    client.stop();
    sendResponse(408,"NRQ Timeout",request);
  }

  String statusLine = client.readStringUntil('\n');

  if (statusLine.indexOf("200") == -1) {
    client.stop();
    sendResponse(503, statusLine, request);
    return;
  }

  // Skip the remaining headers
  while (client.connected() || client.available()) {
    String line = client.readStringUntil('\n');
    if (line == "\r") break;
  }

  // Start sending response
  AsyncResponseStream *response = request->beginResponseStream("application/json");
  uint8_t buffer[512];
  unsigned long timeout = millis() + 5000UL;
  while ((client.connected() || client.available()) && millis() < timeout) {
    int len = client.read(buffer, sizeof(buffer));
    if (len > 0) {
      response->write(buffer, len);
      delay(1);
    }
  }

  client.stop();
  request->send(response);
}

/*
 * Setup / Loop functions
*/

bool playPrimaryService() {

  char speechFile[24];
  int hour, minute;
  SearchResult res;

  if (!audioInitialised || !enableAudioAnnouncements || audioMuted || station.numServices==0) return false;

  bool result = addAudioToQueue(1,1,200); // ding dong
  if (station.service[0].isCancelled) {
    // "operating company"
    if (find_opco_code(station.service[0].opcoId,&res)) {
      result = result && addAudioToQueue(res.folder,res.file);
      // "regret to announce the cancellation of the"
      result = result && addAudioToQueue(1,11);
    } else {
      // "We regret to announce the cancellation of the"
      result = result && addAudioToQueue(1,31);
    }
  } else {
    if (station.platformAvailable && station.service[0].platform[0] && (isdigit(station.service[0].platform[0]) || (station.service[0].platform[0] >= 'A' && station.service[0].platform[0] <= 'D')) && strcmp(station.service[0].platform,"BUS")) {
      if (station.service[0].atPlatform) {
        // "The train now standing at platform "
        result = result && addAudioToQueue(1,16);
      } else {
        // "The next train departing from platform "
        result = result && addAudioToQueue(1,12);
      }
      // ##
      if (find_short_code(station.service[0].platform,&res)) result = result & addAudioToQueue(res.folder,res.file);
      if (station.service[0].atPlatform) {
        // "is the"
        result = result && addAudioToQueue(1,17);
      } else {
        // "will be the"
        result = result && addAudioToQueue(1,28);
      }
    } else {
      // No platform information available
      if (station.service[0].serviceType == BUS) {
        //"The next service departing will be the"
        result = result && addAudioToQueue(1,29);
      } else {
        // "The next train departing will be the"
        result = result && addAudioToQueue(1,13);
      }
    }
  }
  sscanf(station.service[0].sTime, "%d:%d", &hour, &minute);
  // "hour"
  sprintf(speechFile,"%d",hour);
  if (find_short_code(speechFile,&res)) result = result & addAudioToQueue(res.folder,res.file);
  // "minute"
  sprintf(speechFile,"%02d",minute);
  if (find_short_code(speechFile,&res)) result = result && addAudioToQueue(res.folder,res.file);

  if (!station.service[0].isCancelled) {
    if (find_opco_code(station.service[0].opcoId,&res)) {
      // "operating company service to"
      result = result && addAudioToQueue(res.folder+1, res.file);
    } else {
      // "service to"
      result = result && addAudioToQueue(1,24);
    }
  } else {
    // "service to"
    result = result && addAudioToQueue(1,24);
  }

  // "destination"
  if (find_station_by_crs(station.service[0].destinationCrs,&res)) result = result && addAudioToQueue(res.folder,res.file);

  if (station.service[0].viaCrs[0]) {
    // "via"
    result = result && addAudioToQueue(1,26);
    // "destination"
    if (find_station_by_crs(station.service[0].viaCrs,&res)) result = result && addAudioToQueue(res.folder,res.file);
    if (station.service[0].viaCrs2[0]) {
      result = result && addAudioToQueue(1,2);
      if (find_station_by_crs(station.service[0].viaCrs2,&res)) result = result && addAudioToQueue(res.folder,res.file);
    }
  }

  if (!station.service[0].isCancelled) {
    if (station.service[0].serviceType == BUS) {
      // "This is a bus service"
      result = result && addAudioToQueue(1,10,500);
    }
    if (enableAudioCallingList) {
      const char *p = station.callingCrs;

      int count = 0;
      // "calling at"
      result = result && addAudioToQueue(1,6,200);

      while (*p) {
        // Skip separators
        while (*p == ' ' || *p == ',') p++;
        if (*p == '\0') break;

        // Start of code
        const char *codeStart = p;

        // Find end of code
        while (*p && *p != ',' && *p != ' ') p++;

        const char *codeEnd = p;
        size_t len = codeEnd - codeStart;

        // Only accept 3‑letter CRS codes
        if (len == 3) {
          sprintf(speechFile, "%.3s",codeStart);
          count++;

          // Peek ahead: is there another code after this?
          const char *q = p;
          while (*q == ' ' || *q == ',') q++;

          bool hasMore = (*q != '\0');

          if (hasMore) {
            // Normal item
            if (find_station_by_crs(speechFile,&res)) result = result && addAudioToQueue(res.folder,res.file,0);
          } else {
            // Last item
            if (count > 1) {
              result = result && addAudioToQueue(1,2,250);   // "and"
              if (find_station_by_crs(speechFile,&res)) result = result && addAudioToQueue(res.folder,res.file,100);
            } else {
              if (find_station_by_crs(speechFile,&res)) result = result && addAudioToQueue(res.folder,res.file,100);
              result = result && addAudioToQueue(1,21,250);   // "only"
            }
          }
        }
      }
    }

    if (station.service[0].trainLength) {
      // "This train is formed of"
      result = result && addAudioToQueue(1,25);
      // number of coaches
      result = result && addNumberToAudioQueue(station.service[0].trainLength);
      // "coaches"
      result = result && addAudioToQueue(1,23);
    }

    switch (station.service[0].classesAvailable) {
      case 1:
        // "first class seating only"
        result = result && addAudioToQueue(1,3);
        break;
      case 2:
        // "standard class seating only"
        result = result && addAudioToQueue(1,4);
        break;
      case 3:
        // "first and standard class seating is available"
        result = result && addAudioToQueue(1,5);
        break;
    }
  } else {
    // Train is cancelled, do we have a matching explanation
    if (station.serviceMessage[0]) {
      for (int i=0;i<NUM_REASONS;++i) {
        if (std::strstr(station.serviceMessage,problemReasons[i])) {
          result = result && addAudioToQueue(5,i+1);
          break;
        }
      }
    }
  }

  int delayMins = 0;
  if (!station.service[0].isCancelled && isDigit(station.service[0].etd[0])) {
    delayMins = rdmRailData.timeDiff(station.service[0].etd,station.service[0].sTime);
  }
  if ((delayMins > 5 || station.service[0].isDelayed || strcmp(station.service[0].etd,"Delayed")==0) && !station.service[0].isCancelled) {
    if (find_opco_code(station.service[0].opcoId,&res)) {
      // "operating company"
      result = result && addAudioToQueue(res.folder,res.file,200);
      // "apologises for the late running of this service"
      result = result && addAudioToQueue(1,30);
    } else {
      // "we apologise for the late running of this service"
      result = result && addAudioToQueue(1,32);
    }
    // Check if we have a reason
    if (station.serviceMessage[0]) {
      for (int i=0;i<NUM_REASONS;++i) {
        if (std::strstr(station.serviceMessage,problemReasons[i])) {
          result = result && addAudioToQueue(5,i+1);
          break;
        }
      }
    }
  }

  lastAnnouncement = millis();
  return result;
}


//
// The main processing cycle for the National Rail Departures Board
//
void departureBoardLoop() {

  if (millis() > nextDataUpdate && !fetchInProgress && lastUpdateResult != UPD_UNAUTHORISED && !isSleeping && wifiConnected) {
    // Initiate a background update on Core 0
    fetchMode = FETCH_BOARD;
    fetchInProgress = true;
    if (!firstLoad) updateSystemIcons();
    xTaskNotifyGive(fetchTaskHandle);
    if (firstLoad) {
      waitForFirstLoad();
      if (lastUpdateResult == UPD_NO_CHANGE || lastUpdateResult == UPD_SEC_CHANGE) lastUpdateResult = UPD_SUCCESS;
    }
  }

  if (fetchComplete && updateIconVisible) updateSystemIcons();

  if (fetchComplete && lastUpdateResult == UPD_SEC_CHANGE && !isScrollingService && !isSleeping) {
    fetchComplete = false;
    updateRailDepartures();
    if (station.numServices) {
      if (!station.service[0].via[0]) isShowingVia=false;
      drawPrimaryService(isShowingVia);
      u8g2.updateDisplayArea(0,1,32,3);
      if (station.calling[0] && !noScrolling) {
        for (int i=0;i<numMessages;i++) {
          if (strncmp("Calling",line2[i],7)==0) {
            // refresh the calling at times
            sprintf(line2[i],"Calling at: %s",station.calling);
            break;
          }
        }
      }
    }
    if (noScrolling && station.numServices>1) {
      drawServiceLine(1,LINE2);
    }
  }

  if (fetchComplete && lastUpdateResult != UPD_SEC_CHANGE && !isScrollingService && !isSleeping) {
    if ((!isScrollingStops && millis()>=timer) || (!showFullCalling && isShowingCalling) || (!showFullMsgs && !isShowingCalling)) {
      fetchComplete = false;
      // Get the update data if there is any
      if (lastUpdateResult == UPD_SUCCESS) {
        // Retrieve the updated data
        updateRailDepartures();
        drawStationBoard();
      } else if (lastUpdateResult == UPD_NO_CHANGE) {
        lastDataLoadTime = millis();
        noDataLoaded = false;
        dataLoadSuccess++;
        dataLoadFailure=0;
      } else if (lastUpdateResult == UPD_DATA_ERROR || lastUpdateResult == UPD_TIMEOUT || lastUpdateResult == UPD_HTTP_ERROR) {
        lastLoadFailure=millis();
        dataLoadFailure++;
        dataLoadFailureTotal++;
        if (noDataLoaded || dataLoadFailure>MAX_IGNORED_ERRORS) showNoDataScreen();
      } else if (lastUpdateResult == UPD_UNAUTHORISED) {
        showTokenErrorScreen();
        while (true) { delay(1);}
      } else {
        dataLoadFailure++;
        dataLoadFailureTotal++;
      }
    }
  }

  if (audioInitialised && enableAudioAnnouncements && station.numServices && strcmp(station.service[0].serviceId,currentServiceId) && (millis()-lastAnnouncement >= limitTalk || !lastAnnouncement)) {
    strlcpy(currentServiceId,station.service[0].serviceId,sizeof(currentServiceId));
    playPrimaryService();
  } else if (audioInitialised && enableAudioAnnouncements && !audioMuted && enableSecAnnouncments && (millis()-lastAnnouncement >= limitTalk || !lastAnnouncement) && millis()-lastSecAnnouncement >= limitTalk) {
    // Play a security announcement every 4 to 10 mins
    if (millis()-lastSecAnnouncement > random(240000,600000)) {
      lastSecAnnouncement = millis();
      // Get a random security message, different to the last one
      uint8_t secMsg = lastSecMessage;
      while (secMsg == lastSecMessage) secMsg = random(33,44);
      lastSecMessage = secMsg;
      addAudioToQueue(1,1,2000);
      addAudioToQueue(1,secMsg);
    }
  }

  if (millis()>timer && numMessages && !isScrollingStops && !isSleeping && lastUpdateResult!=UPD_UNAUTHORISED && !noScrolling && !noDataLoaded) {
    // Need to start a new scrolling messages line
    prevMessage = currentMessage;
    prevScrollStopsLength = scrollStopsLength;
    currentMessage++;
    if (currentMessage>=numMessages) currentMessage=0;
    scrollStopsXpos=msgMargin;
    scrollStopsYpos=10;
    scrollStopsLength = getStringWidth(line2[currentMessage]);
    isScrollingStops=true;
    if (strncmp("Calling",line2[currentMessage],7)==0) isShowingCalling=true; else isShowingCalling=false;
  }

  // Check if there's a via destination
  if (millis()>viaTimer) {
    if (station.numServices && station.service[0].via[0] && !isSleeping && lastUpdateResult!=UPD_UNAUTHORISED && !noDataLoaded) {
      isShowingVia = !isShowingVia;
      drawPrimaryService(isShowingVia);
      u8g2.updateDisplayArea(0,1,32,3);
      if (isShowingVia) viaTimer = millis()+3000; else viaTimer = millis()+4000;
    }
  }

  if (millis()>serviceTimer && !isScrollingService && !isSleeping && !noServiceClockIsActive && !noDataLoaded && lastUpdateResult!=UPD_UNAUTHORISED) {
    // Need to change to the next service if there is one
    if ((station.numServices <= 1 || (station.numServices==2 && noScrolling)) && !weatherMsg[0]) {
      // There's no other services and no weather so just so static attribution.
      drawServiceLine(1+((station.numServices==2 && noScrolling)?1:0),LINE3);
      serviceTimer = millis() + 30000;
      isScrollingService = false;
    } else {
      prevService = line3Service;
      line3Service++;
      if (station.numServices) {
        if ((line3Service>station.numServices && !weatherMsg[0]) || (line3Service>station.numServices+1 && weatherMsg[0])) line3Service=(noScrolling && station.numServices>1) ? 2:1;  // First 'other' service
      } else {
        if (weatherMsg[0] && line3Service>1) line3Service=0;
      }
      scrollServiceYpos=10;
      isScrollingService = true;
    }
  }

  if (isScrollingStops && millis()>timer && !isSleeping && !noScrolling) {
    blankArea(msgMargin,msgLine,msgWidth,10);
    u8g2.setClipWindow(msgMargin,msgLine,SCREEN_WIDTH,msgLine+10);
    if (scrollStopsYpos) {
      // we're scrolling up the message initially
      // if the previous message didn't scroll then we need to scroll it up off the screen
      if (prevScrollStopsLength && prevScrollStopsLength<msgWidth) {
        if (strncmp("Calling",line2[prevMessage],7)) {
          centreText(line2[prevMessage],scrollStopsYpos+msgLine-12,msgMargin,msgWidth);
        } else {
          u8g2.drawStr(msgMargin,scrollStopsYpos+msgLine-12,line2[prevMessage]); // Handle very short calling at lists
        }
      }
      if (scrollStopsLength<msgWidth && strncmp("Calling",line2[currentMessage],7)) {
        centreText(line2[currentMessage],scrollStopsYpos+msgLine-2,msgMargin,msgWidth); // Centre text if it fits
      } else {
        u8g2.drawStr(msgMargin,scrollStopsYpos+msgLine-2,line2[currentMessage]);
      }
      scrollStopsYpos--;
      if (scrollStopsYpos==0) {
        if (line2[currentMessage][0] == '\xD7') timer=millis()+3000;
        else timer=millis()+1500;
      }
    } else {
      // we're scrolling left
      if (scrollStopsLength<msgWidth && strncmp("Calling",line2[currentMessage],7)) {
        centreText(line2[currentMessage],msgLine-1,msgMargin,msgWidth); // Centre text if it fits
      } else {
        u8g2.drawStr(scrollStopsXpos,msgLine-1,line2[currentMessage]);
      }
      if (scrollStopsLength < msgWidth) {
        // we don't need to scroll this message, it fits so just set a longer timer
        if (line2[currentMessage][0] == '\xD7') timer=millis()+8000;
        else timer=millis()+6000;
        isScrollingStops=false;
      } else {
        scrollStopsXpos--;
        if (scrollStopsXpos < -scrollStopsLength+msgMargin) {
          isScrollingStops=false;
          timer=millis()+500;  // pause before next message
        }
      }
    }
    u8g2.setMaxClipWindow();
  }

  if (isScrollingService && millis()>serviceTimer && !isSleeping && !noServiceClockIsActive) {
    blankArea(0,LINE3,256,9);
    if (scrollServiceYpos) {
      // we're scrolling the service into view
      u8g2.setClipWindow(0,LINE3,256,LINE3+9);
      // if the prev service is showing, we need to scroll it up off
      if (prevService>0) drawServiceLine(prevService,scrollServiceYpos+LINE3-12);
      drawServiceLine(line3Service,scrollServiceYpos+LINE3-1);
      u8g2.setMaxClipWindow();
      scrollServiceYpos--;
      if (scrollServiceYpos==0) {
        serviceTimer=millis()+5000;
        isScrollingService=false;
      }
    }
  }

  if (!isSleeping) {
    // Check if the clock should be updated
    if (!firstLoad && dataLoadFailure <= MAX_IGNORED_ERRORS) drawCurrentTime();

    // To ensure a consistent refresh rate (for smooth text scrolling), we update the screen every 25ms (around 40fps)
    // so we need to wait any additional ms not used by processing so far before sending the frame to the display controller
    delayMs = frameTimeRail - (millis()-refreshTimer);
    if (delayMs>0) delay(delayMs);
    if (!noServiceClockIsActive) u8g2.updateDisplayArea(0,3,32,4); else u8g2.updateDisplayArea(0,6,32,2);
    refreshTimer=millis();
  }
}

//
// Processing loop for London Underground Arrivals board
//
void undergroundArrivalsLoop() {
  bool fullRefresh = false;

  if (millis()>nextDataUpdate && !fetchInProgress && !isSleeping && wifiConnected) {
    // Initiate a background update on Core 0
    fetchMode = FETCH_BOARD;
    fetchInProgress = true;
    if (!firstLoad) updateSystemIcons();
    xTaskNotifyGive(fetchTaskHandle);
    if (firstLoad) waitForFirstLoad();
    if (lastUpdateResult == UPD_NO_CHANGE) lastUpdateResult = UPD_SUCCESS;
  }

  if (fetchComplete && updateIconVisible) updateSystemIcons();

  if (fetchComplete && lastUpdateResult == UPD_NO_CHANGE && !isScrollingPrimary && !isSleeping) {
    fetchComplete = false;
    updateArrivals();
    // Draw the primary service line(s)
    if (station.numServices) {
      drawUndergroundService(0,ULINE1,(showTubeCurrentLocation && isShowingVia && station.origin[0]));
      if (station.numServices>1) drawUndergroundService(1,ULINE2);
    } else {
      u8g2.setFont(Underground10);
      blankArea(0,ULINE1,256,ULINE3-ULINE1);
      centreText("There are no scheduled arrivals at this station.",ULINE1-1);
    }
    fullRefresh = true;
  }

  if (fetchComplete && lastUpdateResult != UPD_NO_CHANGE && (!isScrollingService || !showFullMsgs) && !isScrollingPrimary && !isSleeping) {
    fetchComplete = false;
    isScrollingService = false;
    // Get the updated data
    if (lastUpdateResult == UPD_SUCCESS) {
      updateArrivals();
      drawUndergroundBoard();
    } else if (lastUpdateResult == UPD_DATA_ERROR || lastUpdateResult == UPD_TIMEOUT || lastUpdateResult == UPD_HTTP_ERROR) {
      lastLoadFailure = millis();
      dataLoadFailure++;
      dataLoadFailureTotal++;
      if (noDataLoaded || dataLoadFailure>MAX_IGNORED_ERRORS) showNoDataScreen(); else drawUndergroundBoard();
    } else if (lastUpdateResult == UPD_UNAUTHORISED) {
      showTokenErrorScreen();
      while (true) delay(10);
    } else {
      dataLoadFailure++;
      dataLoadFailureTotal++;
    }
  }

  // Check if we're showing currentLocation
  if (showTubeCurrentLocation && millis()>viaTimer) {
    if (station.numServices && station.origin[0] && !isSleeping && lastUpdateResult!=UPD_UNAUTHORISED && !noDataLoaded) {
      isShowingVia = !isShowingVia;
      drawUndergroundService(0,ULINE1,isShowingVia);
      u8g2.updateDisplayArea(0,1,32,3);
      if (isShowingVia) viaTimer = millis()+3000; else viaTimer = millis()+8000;
    }
  }

  // Scrolling the additional services
  if (millis()>serviceTimer && !isScrollingService && !isSleeping && !noDataLoaded && lastUpdateResult!=UPD_UNAUTHORISED) {
    if (station.numServices<=2 && numMessages==1 && attributionScrolled) {
      // There are no additional services to scroll in so static attribution.
      serviceTimer = millis() + 30000;
    } else {
      // Need to change to the next service or message if there is one
      attributionScrolled = true;
      prevService = line3Service;
      line3Service++;
      scrollServiceYpos=11;
      scrollStopsXpos=0;
      isScrollingService = true;
      if (line3Service>=station.numServices) {
        // Showing the messages
        prevMessage = currentMessage;
        prevScrollStopsLength = scrollStopsLength;  // Save the length of the previous message
        currentMessage++;
        if (currentMessage>=numMessages) {
          if (station.numServices>2) {
            line3Service=2;
            currentMessage=-1; // Rollover back to services
          } else {
            line3Service = station.numServices;
            currentMessage=0;
          }
        }
        scrollStopsLength = getStringWidth(line2[currentMessage]);
      } else {
        scrollStopsLength=SCREEN_WIDTH;
      }
    }
  }

  if (isScrollingService && millis()>serviceTimer && !isSleeping) {
    blankArea(0,ULINE3,256,10);
    if (scrollServiceYpos) {
      // we're scrolling up the message initially
      u8g2.setClipWindow(0,ULINE3,256,ULINE3+10);
      // Was the previous display a service?
      if (prevService<station.numServices) {
        drawUndergroundService(prevService,scrollServiceYpos+ULINE3-13);
      } else {
        // if the previous message didn't scroll then we need to scroll it up off the screen
        if (prevScrollStopsLength && prevScrollStopsLength<256) centreText(line2[prevMessage],scrollServiceYpos+ULINE3-13);
      }
      // Is this entry a service?
      if (line3Service<station.numServices) {
        drawUndergroundService(line3Service,scrollServiceYpos+ULINE3-1);
      } else {
        if (scrollStopsLength<256) centreText(line2[currentMessage],scrollServiceYpos+ULINE3-2); // Centre text if it fits
        else u8g2.drawStr(0,scrollServiceYpos+ULINE3-2,line2[currentMessage]);
      }
      u8g2.setMaxClipWindow();
      scrollServiceYpos--;
      if (scrollServiceYpos==0) {
        if (line3Service<station.numServices) {
          serviceTimer=millis()+3500;
          isScrollingService=false;
        } else {
          serviceTimer=millis()+500;
        }
      }
    } else {
      // we're scrolling left
      if (scrollStopsLength<256) centreText(line2[currentMessage],ULINE3-1); // Centre text if it fits
      else u8g2.drawStr(scrollStopsXpos,ULINE3-1,line2[currentMessage]);
      if (scrollStopsLength < 256) {
        // we don't need to scroll this message, it fits so just set a longer timer
        serviceTimer=millis()+3000;
        isScrollingService=false;
      } else {
        scrollStopsXpos--;
        if (scrollStopsXpos < -scrollStopsLength) {
          isScrollingService=false;
          serviceTimer=millis()+500;  // pause before next message
        }
      }
    }
  }

  if (isScrollingPrimary && !isSleeping) {
    blankArea(0,ULINE1,256,ULINE3-ULINE1);
    fullRefresh = true;
    // we're scrolling the primary service(s) into view
    u8g2.setClipWindow(0,ULINE1,256,ULINE1+10);
    if (station.numServices) drawUndergroundService(0,scrollPrimaryYpos+ULINE1-1);
    else centreText("There are no scheduled arrivals at this station.",scrollPrimaryYpos+ULINE1-1);
    if (station.numServices>1) {
      u8g2.setClipWindow(0,ULINE2,256,ULINE2+10);
      drawUndergroundService(1,scrollPrimaryYpos+ULINE2-1);
    }
    u8g2.setMaxClipWindow();
    scrollPrimaryYpos--;
    if (scrollPrimaryYpos==0) {
      isScrollingPrimary=false;
    }
  }

  if (!isSleeping) {
    // Check if the clock should be updated
    if (!noDataLoaded && dataLoadFailure <= MAX_IGNORED_ERRORS) drawCurrentTimeUG();

    delayMs = frameTimeTube - (millis()-refreshTimer);
    if (delayMs>0) delay(delayMs);
    if (fullRefresh) u8g2.updateDisplayArea(0,1,32,6); else u8g2.updateDisplayArea(0,5,32,2);
    refreshTimer=millis();
  }
}

//
// Processing loop for Bus Departures board
//
void busDeparturesLoop() {
  bool fullRefresh = false;

  if (millis()>nextDataUpdate && !fetchInProgress && !isSleeping && wifiConnected) {
    // Initiate a background update on Core 0
    fetchMode = FETCH_BOARD;
    fetchInProgress = true;
    if (!firstLoad) updateSystemIcons();
    xTaskNotifyGive(fetchTaskHandle);
    if (firstLoad) waitForFirstLoad();
    if (lastUpdateResult == UPD_NO_CHANGE) lastUpdateResult = UPD_SUCCESS;
  }

  if (fetchComplete && updateIconVisible) updateSystemIcons();

  if (fetchComplete && lastUpdateResult == UPD_NO_CHANGE) {
    fetchComplete=false;
    updateBusDepartures();
    // Draw the primary service line(s)
    if (station.numServices) {
      drawBusService(0,ULINE1,busDestX);
      if (station.numServices>1) drawBusService(1,ULINE2,busDestX);
    } else {
      u8g2.setFont(NatRailSmall9);
      blankArea(0,ULINE1,256,ULINE3-ULINE1);
      centreText("There are no scheduled services at this stop.",ULINE1-1);
    }
    fullRefresh = true;
  }

  if (fetchComplete && lastUpdateResult != UPD_NO_CHANGE && !isScrollingService && !isScrollingPrimary && !isSleeping) {
    fetchComplete = false;
    if (lastUpdateResult == UPD_SUCCESS) {
      updateBusDepartures();
      drawBusDeparturesBoard();
    } else if (lastUpdateResult == UPD_DATA_ERROR || lastUpdateResult == UPD_TIMEOUT || lastUpdateResult == UPD_HTTP_ERROR) {
      lastLoadFailure = millis();
      dataLoadFailure++;
      dataLoadFailureTotal++;
      if (noDataLoaded || dataLoadFailure>MAX_IGNORED_ERRORS) showNoDataScreen(); else drawBusDeparturesBoard();
    } else if (lastUpdateResult == UPD_UNAUTHORISED) {
      showTokenErrorScreen();
      while (true) delay(10);
    } else {
      dataLoadFailure++;
      dataLoadFailureTotal++;
    }
  }

  // Scrolling the additional services
  if (millis()>serviceTimer && !isScrollingPrimary && !isScrollingService && !isSleeping && !noDataLoaded && lastUpdateResult!=UPD_UNAUTHORISED) {
    // Need to change to the next service if there is one
    if (station.numServices<=2 && messages.numMessages==1) {
      // There are no additional services or weather to scroll in so static attribution.
      serviceTimer = millis() + 10000;
      line3Service=station.numServices;
    } else {
      // Need to change to the next service or message
      prevService = line3Service;
      line3Service++;
      scrollServiceYpos=11;
      isScrollingService = true;
      if (line3Service>=station.numServices) {
        // Showing the messages
        prevMessage = currentMessage;
        currentMessage++;
        if (currentMessage>=messages.numMessages) {
          if (station.numServices>2) {
            line3Service = 2;
            currentMessage=-1; // Rollover back to services
          } else {
            line3Service = station.numServices;
            currentMessage=0;
          }
        }
      }
    }
  }

  if (isScrollingService && millis()>serviceTimer && !isSleeping) {
    if (scrollServiceYpos) {
      blankArea(0,ULINE3,256,10);
      // we're scrolling up the message
      u8g2.setClipWindow(0,ULINE3,256,ULINE3+10);
      // Was the previous display a service?
      if (prevService<station.numServices) {
        drawBusService(prevService,scrollServiceYpos+ULINE3-13,busDestX);
      } else {
        // Scrolling up the previous message
        centreText(line2[prevMessage],scrollServiceYpos+ULINE3-13);
      }
      // Is this entry a service?
      if (line3Service<station.numServices) {
        drawBusService(line3Service,scrollServiceYpos+ULINE3-1,busDestX);
      } else {
        centreText(line2[currentMessage],scrollServiceYpos+ULINE3-2);
      }
      u8g2.setMaxClipWindow();
      scrollServiceYpos--;
      if (scrollServiceYpos==0) {
        serviceTimer = millis()+2800;
        if (station.numServices<=2) serviceTimer+=3000;
      }
    } else isScrollingService=false;
  }

  if (isScrollingPrimary && !isSleeping) {
    blankArea(0,ULINE1,256,ULINE3-ULINE1+10);
    fullRefresh = true;
    // we're scrolling the primary service(s) into view
    u8g2.setClipWindow(0,ULINE1,256,ULINE1+10);
    if (station.numServices) drawBusService(0,scrollPrimaryYpos+ULINE1-1,busDestX);
    else centreText("There are no scheduled services at this stop.",scrollPrimaryYpos+ULINE1-1);
    if (station.numServices>1) {
      u8g2.setClipWindow(0,ULINE2,256,ULINE2+10);
      drawBusService(1,scrollPrimaryYpos+ULINE2-1,busDestX);
    }
    if (station.numServices>2) {
      u8g2.setClipWindow(0,ULINE3,256,ULINE3+10);
      drawBusService(2,scrollPrimaryYpos+ULINE3-1,busDestX);
    } else if (station.numServices<3 && messages.numMessages==1) {
      // scroll up the attribution once...
      u8g2.setClipWindow(0,ULINE3,256,ULINE3+10);
      centreText(btAttribution,scrollPrimaryYpos+ULINE3-1);
    }
    u8g2.setMaxClipWindow();
    scrollPrimaryYpos--;
    if (scrollPrimaryYpos==0) {
      isScrollingPrimary=false;
      serviceTimer = millis()+2800;
    }
  }

  if (!isSleeping) {
    // just use the Tube clock for bus mode
    if (!noDataLoaded && dataLoadFailure <= MAX_IGNORED_ERRORS) if (drawCurrentTimeUG()) u8g2.setFont(NatRailSmall9);

    delayMs = frameTimeBus - (millis()-refreshTimer);
    if (delayMs>0) delay(delayMs);
    if (fullRefresh) u8g2.updateDisplayArea(0,1,32,6); else u8g2.updateDisplayArea(0,5,32,2);
    refreshTimer=millis();
  }
}

void actionTap(byte action) {
  if (action == 1) {
    NSEclockIsActive = !NSEclockIsActive;
  } else if (action == 2) {
    if (audioInitialised && enableAudioAnnouncements) {
      audioMuted = !audioMuted;
      xQueueReset(audioQueue);
      if (!audioMuted) addAudioToQueue(1,9);  // "Audio On"
      else addAudioToQueue(1,8); // "Audio Off"
      updateSystemIcons();
    }
  }
}

void doDFPlayerTest() {
  if (audioInitialised && enableAudioAnnouncements) xQueueReset(audioQueue);

  DFStatus = mp3Player.reset(true);
  DfTestResults[1] = DFStatus;
  DfTestResults[2] = mp3Player.responseTimeMs;
  DfTestResults[0] = 1;
  delay(2000); // wait for reset to finish

  int fw = mp3Player.query(DFP_CMD_FIRMWARE);
  DfTestResults[3] = fw;
  DfTestResults[0] = 3;

  int tracks = mp3Player.query(DFP_CMD_TOTAL_TRACKS_SD,0,5);
  DfTestResults[4] = tracks;
  DfTestResults[0] = 4;

  if (enableAudioAnnouncements) {
    mp3Player.setVolume(0);
    int saveVoice = voice;
    voice = 1;
    delay(500);

    isBusy = true;
    addAudioToQueue(1,16);
    while (isBusy) delay(5);
    DfTestResults[5] = playDelay;
    DfTestResults[0] = 5;
    delay(500);

    isBusy = true;
    addAudioToQueue(7,250);
    while (isBusy) delay(5);
    DfTestResults[6] = playDelay;
    DfTestResults[0] = 6;
    delay(500);

    isBusy = true;
    addAudioToQueue(20,80);
    while (isBusy) delay(5);
    DfTestResults[7] = playDelay;
    DfTestResults[0] = 7;
    delay(500);

    isBusy = true;
    addAudioToQueue(32,15);
    while (isBusy) delay(5);
    DfTestResults[8] = playDelay;
    DfTestResults[0] = 9;
    delay(3500);

    voice = saveVoice;
    configDayNight();
  } else {
    DfTestResults[0] = 9;
  }
  testingDF = false;

}

// The Core 0 Background Task
void fetchDeparturesTask(void *pvParameters) {
  while(true) {
    // Put task to sleep until triggered by Core 1
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    // Perform the requested data update...
    fetchInProgress = true;
    switch (fetchMode) {
      case FETCH_BOARD:
        switch (boardMode) {
          case MODE_RAIL:
            if (useRDMclient) {
              lastUpdateResult = rdmRailData.fetchDepartures(&station,&messages,locationCode,rdmDeparturesApiKey,rdmServiceApiKey,MAXBOARDSERVICES,enableBus,callingCrsCode,locationCleanFilter,nrTimeOffset,(showLastSeen && !noScrolling),showServiceMsgs,showCallingTimes);
            } else {
              lastUpdateResult = darwinRailData.fetchDepartures(&station,&messages,locationCode,nrToken,MAXBOARDSERVICES,enableBus,callingCrsCode,locationCleanFilter,nrTimeOffset,(showLastSeen && !noScrolling),showServiceMsgs,showCallingTimes);
            }
            nextDataUpdate = millis()+apiRefreshRate;
            break;
          case MODE_TUBE:
            lastUpdateResult = tfldata.fetchArrivals(&station,&messages,locationCode,lineId,lineDirection,(noScrolling || !showServiceMsgs),tflAppKey);
            nextDataUpdate = millis() + UGDATAUPDATEINTERVAL; // default update freq
            break;
          case MODE_BUS:
            lastUpdateResult = busdata.fetchDepartures(&station,locationCode,locationCleanFilter);
            nextDataUpdate = millis() + BUSDATAUPDATEINTERVAL;
            break;
        }
        fetchComplete = true;
        break;

      case FETCH_WEATHER:
        // Update the weather forecast
        lastWeatherUpdateResult = currentWeather.updateWeather(openWeatherMapApiKey, locationLat, locationLon);
        nextWeatherUpdate = millis() + WEATHERUPDATEINTERVAL; // update every 20 mins
        weatherFetchComplete = true;
        break;

      case FETCH_RSS:
        // Update the RSS headlines
        lastRssUpdateResult=rss.loadFeed(rssURL);
        nextRssUpdate = millis() + RSSUPDATEINTERVAL;
        rssFetchComplete = true;
        break;
    }

    // Signal to Core 1 that the fetch is complete
    fetchInProgress = false;
  }
}

// The Core 0 Background Audio Player Task
void AudioTask(void *pvParameters) {
  AudioCommand cmd;
  bool waitingToPlay = false;
  unsigned long playRequestedTime;

  for (;;) {
    // DFBUSY_PIN is LOW when active playing
    bool isPlaying = mp3Player.isPlaying();

    // Clear waiting state once hardware acknowledges playback start or after timeout (if track does not exist on card)
    if ((isPlaying && waitingToPlay) || (!isPlaying && waitingToPlay && millis()-playRequestedTime > 2000)) {
      waitingToPlay = false;
      playDelay = millis()-playRequestedTime;
      isBusy = false;
    }

    if (!isPlaying && !waitingToPlay) {
      // Block for up to 50ms waiting for a command (yields CPU to IDLE)
      if (xQueueReceive(audioQueue, &cmd, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (cmd.delay > 0) {
          vTaskDelay(pdMS_TO_TICKS(cmd.delay));
        }
        waitingToPlay = true;
        mp3Player.playFolderFile(cmd.folderNumber, cmd.fileNumber);
        playRequestedTime = millis();
      }
    } else {
      // Yield CPU to IDLE task while track plays or hardware responds
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
}

//
// Setup code
//
void setup(void) {

  Serial2.begin(9600,SERIAL_8N1,22,17);  // Audio comms to mp3Player

  // These are the default wsdl XML SOAP entry points. They can be overridden in the config.json file if necessary
  strlcpy(wsdlHost,"lite.realtime.nationalrail.co.uk",sizeof(wsdlHost));
  strlcpy(wsdlAPI,"/OpenLDBWS/wsdl.aspx?ver=2021-11-01",sizeof(wsdlAPI));
  u8g2.begin();                       // Start the OLED panel
  u8g2.setContrast(brightness);       // Initial brightness
  u8g2.setDrawColor(1);               // Only a monochrome display, so set the colour to "on"
  u8g2.setFontMode(1);                // Transparent fonts
  u8g2.setFontRefHeightAll();         // Count entire font height
  u8g2.setFontPosTop();               // Reference from top
  u8g2.setFont(NatRailTall12);
  String buildDate = String(__DATE__);
  String notice = "\x80 " + buildDate.substring(buildDate.length()-4) + " Gadec Software (github.com/gadec-uk)";

  LittleFS.begin(true);                       // Start the File System, format if necessary
  strcpy(station.location,"");                // No default location
  strcpy(weatherMsg,"");                      // No weather message
  strcpy(nrToken,"");                         // No default National Rail token
  strcpy(tflAppKey,"");                       // No default TfL app_key
  loadApiKeys();                              // Load the API keys from the apiKeys.json
  loadConfig(true);                           // Load the configuration settings from config.json
  u8g2.setContrast(brightness);               // Set the panel brightness to the user saved level
  if (flipScreen) u8g2.setFlipMode(1);
  u8g2.clearBuffer();
  u8g2.drawXBM(81,0,gadeclogo_width,gadeclogo_height,gadeclogo_bits);
  centreText(notice.c_str(),48);
  u8g2.sendBuffer();
  delay(2800);
  // Check for presence of audio hardware
  DFStatus = mp3Player.reset(true);
  if (DFStatus != 2) {
    DFError = mp3Player.getLastResult();
    enableAudioAnnouncements = false;
  } else {
    audioInitialised = true;
  }
  if (mp3Player.responseTimeMs < 1900) delay(1900 - mp3Player.responseTimeMs);

  u8g2.clearBuffer();
  drawStartupHeading();
  u8g2.sendBuffer();
  progressBar("Connecting to Wi-Fi",20);
  WiFi.mode(WIFI_MODE_NULL);        // Reset the WiFi
  WiFi.setSleep(WIFI_PS_NONE);      // Turn off WiFi Powersaving
  WiFi.hostname(hostname);          // Set the hostname ("Departures Board")
  WiFi.mode(WIFI_STA);              // Enter WiFi station mode

  WiFiManager wm;                             // Start WiFiManager
  wm.setAPCallback(wmConfigModeCallback);     // Set the callback for config mode notification
  wm.setWiFiAutoReconnect(true);              // Attempt to auto-reconnect WiFi
  wm.setConnectTimeout(8);
  wm.setConnectRetries(2);
  std::vector<const char *> menu = {"wifi","exit"};
  wm.setMenu(menu);

  bool result = wm.autoConnect("Departures Board");    // Attempt to connect to WiFi (or enter interactive configuration mode)
  if (!result || wifiConfigured) {
    // Need to restart after config (cannot reuse port)
    ESP.restart();
  }

  // Wait for WiFi connection
  while (WiFi.status() != WL_CONNECTED) {
    delay(200);
  }

  // Get our IP address and store
  updateMyUrl();
  if (MDNS.begin(hostname)) {
    MDNS.addService("http","tcp",80);
  }

  wifiConnected=true;
  WiFi.setAutoReconnect(true);
  u8g2.clearBuffer();                                             // Clear the display
  drawStartupHeading();                                           // Draw the startup heading
  char ipBuff[17];
  WiFi.localIP().toString().toCharArray(ipBuff,sizeof(ipBuff));   // Get the IP address of the ESP32
  log_i("IP: %s",ipBuff);
  centreText(ipBuff,53);                                          // Display the IP address
  progressBar("Wi-Fi Connected",30);
  u8g2.sendBuffer();                                              // Send to OLED panel

  // Configure the local webserver paths
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleRoot(request);
  });
  server.on("/erasewifi", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleEraseWiFi(request);
  });
  server.on("/factoryreset", HTTP_GET, [](AsyncWebServerRequest *request){handleFactoryReset(request);});
  server.on("/info", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleInfo(request);
  });
  server.on("/formatffs", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleFormatFFS(request);
  });
  server.on("/dir", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleStreamGzipFlashFile(request->url(), dirhtm, sizeof(dirhtm),request);
  });
  server.on("/ls", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleDirJson(request);
  });
  server.onNotFound([](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleNotFound(request);
  });
  server.on("/del", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleDeleteJson(request);
  });
  server.on("/reboot", HTTP_GET, [](AsyncWebServerRequest *request){handleReboot(request);});
  server.on("/stationpicker", HTTP_GET, [](AsyncWebServerRequest *request){handleStationPicker(request);});
  server.on("/firmware", HTTP_GET, [](AsyncWebServerRequest *request){handleFirmwareInfo(request);});
  server.on("/brightness", HTTP_GET, [](AsyncWebServerRequest *request){handleBrightness(request);});
  server.on("/ota", HTTP_GET, [](AsyncWebServerRequest *request){handleOtaUpdate(request);});
  server.on("/control", HTTP_GET, [](AsyncWebServerRequest *request){handleControl(request);});
  server.on("/vol", HTTP_GET, [](AsyncWebServerRequest *request){handleVolume(request);});
  server.on("/dftest", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleDftest(request);
  });
  server.on("/screen.bmp", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (!ensureAuthenticated(request)) return;
    streamScreenBMP(u8g2, request);
  });
  //
  // Save settings returned by the Web GUI
  //
  server.on("/savesettings", HTTP_POST, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) {
      File *file = reinterpret_cast<File *>(request->_tempObject);
      request->_tempObject = nullptr;
      if (file) {
        file->close();
        delete file;
      }
      return;
    }

    File *file = reinterpret_cast<File *>(request->_tempObject);
    request->_tempObject = nullptr;

    if (!file || !(*file)) {
      if (file) {
        file->close();
        delete file;
      }
      sendResponse(500, "Upload failed", request);
      return;
    }

    file->close();
    delete file;

    File checkFile = LittleFS.open("/config.tmp", FILE_READ);
    JsonDocument doc;
    DeserializationError err = checkFile ? deserializeJson(doc, checkFile) : DeserializationError::InvalidInput;
    checkFile.close();

    if (err) {
      LittleFS.remove("/config.tmp");
      sendResponse(400, "Invalid JSON format. No changes have been saved.", request);
      return;
    }

    if (LittleFS.exists("/config.json") && !LittleFS.remove("/config.json")) {
      LittleFS.remove("/config.tmp");
      sendResponse(500, "Failed to replace existing configuration file", request);
      return;
    }

    if (!LittleFS.rename("/config.tmp", "/config.json")) {
      LittleFS.remove("/config.tmp");
      sendResponse(500, "Upload failed (could not rename temporary file)", request);
      return;
    }

    if ((!railIsSet && !tubeIsSet && !busIsSet) || (!nrToken[0] && rdmDeparturesApiKey=="" && boardMode==MODE_RAIL) || request->hasParam("reboot")) {
      // First time setup or base config change, we need a full reboot
      if (request->hasParam("refresh")) sendResponse(200,"Configuration saved. The Departures Board will now restart.\n\nPlease refresh this page for password changes to take effect.",request);
      else sendResponse(200,"Configuration saved. The Departures Board will now restart.",request);
      restartTimer.once(1, []() { ESP.restart(); });
    } else {
      if (request->hasParam("refresh")) sendResponse(200,"Configuration updated. The Departures Board will update shortly.\n\nPlease refresh this page for password changes to take effect.",request);
      else sendResponse(200,"Configuration updated. The Departures Board will update shortly.",request);
      softResetNeeded = true;
    }
  }, NULL, [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (!ensureAuthenticated(request)) return;
    if (!index) {
      size_t contentLength = request->header("Content-Length").toInt();
      size_t available = (LittleFS.totalBytes() > LittleFS.usedBytes() + 1024)
                          ? (LittleFS.totalBytes() - LittleFS.usedBytes() - 1024)
                          : 0;
      if (contentLength > available + 2048) return;

      if (LittleFS.exists("/config.tmp")) LittleFS.remove("/config.tmp");

      File *file = new File(LittleFS.open("/config.tmp", FILE_WRITE));
      if (!*file) {
        delete file;
        return;
      }
      request->_tempObject = file;
    }

    File *file = reinterpret_cast<File *>(request->_tempObject);
    if (!file) return;

    if (len && file->write(data, len) != len) {
      file->close();
      delete file;
      request->_tempObject = nullptr;
      LittleFS.remove("/config.tmp");
      return;
    }
  });

  //
  // Save the API keys returned from the Web GUI
  //
  server.on("/savekeys", HTTP_POST, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) {
      File *file = reinterpret_cast<File *>(request->_tempObject);
      request->_tempObject = nullptr;
      if (file) {
        file->close();
        delete file;
      }
      return;
    }

    File *file = reinterpret_cast<File *>(request->_tempObject);
    request->_tempObject = nullptr;

    if (!file || !(*file)) {
      if (file) {
        file->close();
        delete file;
      }
      sendResponse(500, "Upload failed", request);
      return;
    }

    file->close();
    delete file;

    File checkFile = LittleFS.open("/apikeys.tmp", FILE_READ);
    JsonDocument doc;
    DeserializationError err = checkFile ? deserializeJson(doc, checkFile) : DeserializationError::InvalidInput;
    checkFile.close();

    if (err) {
      LittleFS.remove("/apikeys.tmp");
      sendResponse(400, "Invalid JSON format. No changes have been saved.", request);
      return;
    }

    if (LittleFS.exists("/apikeys.json") && !LittleFS.remove("/apikeys.json")) {
      LittleFS.remove("/apikeys.tmp");
      sendResponse(500, "Failed to replace existing API keys file", request);
      return;
    }

    if (!LittleFS.rename("/apikeys.tmp", "/apikeys.json")) {
      LittleFS.remove("/apikeys.tmp");
      sendResponse(500, "Upload failed (could not rename temporary file)", request);
      return;
    }

    // Load/Update the API Keys in memory
    String msg = "The API keys have been saved successfully.";
    loadApiKeys();
    if (!nrToken[0] && !rdmDeparturesApiKey.length()) msg+="\n\nNote: Only Tube and Bus Departures will be available without either Rail Data or National Rail keys.";
    // If all location codes are blank we're in the setup process. If not, the keys have been changed so just reboot.
    if (!railIsSet && !tubeIsSet && !busIsSet) {
      sendResponse(200,msg,request);
      writeDefaultConfig();
      showSetupCrsHelpScreen();
    } else {
      msg += "\n\nThe Departures Board will now restart.";
      sendResponse(200,msg,request);
      restartTimer.once(1, []() { ESP.restart(); });
    }
  }, NULL, [](AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total) {
    if (!ensureAuthenticated(request)) return;
    if (!index) {
      size_t contentLength = request->header("Content-Length").toInt();
      size_t available = (LittleFS.totalBytes() > LittleFS.usedBytes() + 1024)
                          ? (LittleFS.totalBytes() - LittleFS.usedBytes() - 1024)
                          : 0;
      if (contentLength > available + 2048) return;

      if (LittleFS.exists("/apikeys.tmp")) LittleFS.remove("/apikeys.tmp");

      File *file = new File(LittleFS.open("/apikeys.tmp", FILE_WRITE));
      if (!*file) {
        delete file;
        return;
      }
      request->_tempObject = file;
    }

    File *file = reinterpret_cast<File *>(request->_tempObject);
    if (!file) return;

    if (len && file->write(data, len) != len) {
      file->close();
      delete file;
      request->_tempObject = nullptr;
      LittleFS.remove("/apikeys.tmp");
      return;
    }
  });

  //
  // Handle uploads to LittleFS
  //
  server.on("/upload", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) return;
    handleStreamGzipFlashFile(request->url(), uploadhtm, sizeof(uploadhtm),request);
  });
  server.on("/upload", HTTP_POST, [](AsyncWebServerRequest *request){
    if (!ensureAuthenticated(request)) {
      File *file = reinterpret_cast<File *>(request->_tempObject);
      request->_tempObject = nullptr;
      if (file) {
        file->close();
        delete file;
      }
      return;
    }

    File *file = reinterpret_cast<File *>(request->_tempObject);
    request->_tempObject = nullptr;

    if (!file || !(*file)) {
      if (file) {
        file->close();
        delete file;
      }
      sendResponse(500, "Upload failed", request);
      return;
    }

    file->close();
    delete file;
    sendResponse(200, "OK", request);
  },
  [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
    if (!ensureAuthenticated(request)) return;

    String path = filename.startsWith("/") ? filename : ("/" + filename);

    if (!index) {
      if (!filename.length()) return;

      size_t contentLength = request->header("Content-Length").toInt();
      size_t available = (LittleFS.totalBytes() > LittleFS.usedBytes() + 1024)
                          ? (LittleFS.totalBytes() - LittleFS.usedBytes() - 1024)
                          : 0;
      if (contentLength > available + 2048) return;

      if (LittleFS.exists(path)) LittleFS.remove(path);

      File *file = new File(LittleFS.open(path, FILE_WRITE));
      if (!*file) {
        delete file;
        return;
      }
      request->_tempObject = file;
    }

    File *file = reinterpret_cast<File *>(request->_tempObject);
    if (!file) return;

    if (len && file->write(data, len) != len) {
      file->close();
      delete file;
      request->_tempObject = nullptr;
      LittleFS.remove(path);
      return;
    }
  });

  //
  // Handle manual firmware updates at /update
  //
  server.on("/update", HTTP_GET, [](AsyncWebServerRequest *request){
    if (!usePassword) {
      sendResponse(403,"Manual updates are not allowed without authentication enabled",request);
      return;
    }
    if (!ensureAuthenticated(request)) return;
    handleStreamGzipFlashFile(request->url(), updatehtm, sizeof(updatehtm),request);
  });
  server.on("/update", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!usePassword) {
      sendResponse(500,"Updates not allowed without authentication enabled",request);
      return;
    }
    if (!ensureAuthenticated(request)) return;
    // Check if the Update library encountered any errors.
    bool shouldReboot = !Update.hasError();

    // Create a response. The AJAX script is just looking for a successful HTTP status.
    AsyncWebServerResponse *response = request->beginResponse((shouldReboot ? 200 : 500), "text/plain", (shouldReboot ? "OK" : "FAIL"));
    response->addHeader("Connection", "close");
    request->send(response);

    // If successful, restart the ESP32 to boot into the new firmware
    if (shouldReboot) restartTimer.once(0.5, []() { ESP.restart(); });
  }, [](AsyncWebServerRequest *request, String filename, size_t index, uint8_t *data, size_t len, bool final) {
    if (!usePassword || !ensureAuthenticated(request)) {
      if (final) sendResponse(500,"Updates not allowed without authentication enabled",request);
      return;
    }

    if (!index) {
      // First chunk: Initialize the OTA Update
      // UPDATE_SIZE_UNKNOWN tells the library to just accept chunks until 'final' is true
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
        log_e("Firmware flash update begin failed");
      }
    }

    // Write chunk data to the flash memory
    if (!Update.hasError() && len) {
      if (Update.write(data, len) != len) {
        log_e("Firmware flash update write chunk failed");
      }
    }

    // Final chunk: Close the OTA process
    if (final) {
      if (!Update.end(true)) {
        log_e("Firmware flash update end failed");
      }
    }
  });

  server.begin();     // Start the local web server

  // Check for Firmware updates?
  if (firmwareUpdates) {
    progressBar("Checking for firmware updates",40);
    if (ghUpdate.getLatestRelease()==UPD_SUCCESS) {
      checkForFirmwareUpdate();
    } else {
      for (int i=15;i>=0;i--) {
        showUpdateCompleteScreen("Firmware Update Check Failed","Unable to retrieve latest release information.",jsonKeyBuffer.lastResultMessage,"",i,false);
        delay(1000);
      }
      u8g2.clearDisplay();
      drawStartupHeading();
      u8g2.sendBuffer();
    }
  }
  checkPostWebUpgrade();

  // First time configuration?
  if ((!railIsSet && !tubeIsSet && !busIsSet) || (!nrToken[0] && rdmDeparturesApiKey=="" && boardMode==MODE_RAIL)) {
    if (!apiKeys) showSetupKeysHelpScreen();
    else showSetupCrsHelpScreen();
    // First time setup mode will exit with a reboot, so just loop here forever
    while (true) { delay(10); }
  }

  configTzTime(ukTimezone, "uk.pool.ntp.org","time.cloudflare.com","time.windows.com");
  if (timezone!="") {
    setenv("TZ",timezone.c_str(),1);
    tzset();
  }

  // Check the clock has been set successfully before continuing
  int p=50;
  int ntpAttempts=0;
  bool ntpResult=true;
  progressBar("Setting the system clock...",50);
  if(!getLocalTime(&timeinfo,2000)) {              // attempt to set the clock from NTP
    do {
      ntpResult = getLocalTime(&timeinfo,2000);
      ntpAttempts++;
      p+=2;
      progressBar("Setting the system clock...",p);
      if (p>80) p=45;
    } while ((!ntpResult) && (ntpAttempts<10));
  }
  if (!ntpResult) {
    // Sometimes NTP/UDP fails. A reboot usually fixes it.
    progressBar("Failed to set the clock. Rebooting in 5 sec.",0);
    delay(5000);
    ESP.restart();
  }
  prevUpdateCheckDay = timeinfo.tm_mday;
  sprintf(currentTime,"%02d:%02d:%02d",timeinfo.tm_hour,timeinfo.tm_min,timeinfo.tm_sec);

  // Reload settings (clock has now been set)
  loadConfig();

  if (enableAudioAnnouncements) {
    // Create Inter-Core Queue, holds up to MAX_QUEUE_SIZE (60) play requests.
    audioQueue = xQueueCreate(MAX_QUEUE_SIZE, sizeof(AudioCommand));

    // Create background audio task on Core 0
    xTaskCreatePinnedToCore(
        AudioTask,       // Task function
        "AudioTask",     // Task name
        8192,            // Stack size in words
        NULL,            // Parameters
        2,               // Priority (Higher priority than background tasks)
        NULL,            // Task handle
        0                // Core ID: 0
    );
  }

  station.numServices=0;
  currentServiceId[0] = '\0';

  if (rssEnabled && boardMode!=MODE_BUS) {
    progressBar("Loading RSS headlines feed",60);
    updateRssFeed();
  }

  if (weatherEnabled) {
    progressBar("Getting weather conditions",64);
    updateCurrentWeather(locationLat,locationLon);
  }

  // Create the background task pinned to Core 0
  xTaskCreatePinnedToCore(
    fetchDeparturesTask,  // Task function
    "FetchTask",          // Task name
    10240,                // Stack size (CRITICAL: Needs to be large for SSL/XML)
    NULL,                 // Task parameters
    1,                    // Priority
    &fetchTaskHandle,     // Task handle
    0                     // Core 0 (Network/Background core)
  );

  if (boardMode == MODE_RAIL) {
      if (!useRDMclient) {
        // Using legacy darwin XML client
        progressBar("Initialising National Rail interface",67);
        int res = darwinRailData.init(wsdlHost, wsdlAPI);
        if (res != UPD_SUCCESS) {
          showWsdlFailureScreen();
          while (true) {delay(1);}
        }
      }
      progressBar("Initialising National Rail interface",70);
      rdmRailData.cleanFilter(locationFilter,locationCleanFilter,sizeof(locationFilter));
      startupProgressPercent=70;
  } else if (boardMode == MODE_TUBE) {
      progressBar("Initialising TfL interface",70);
      startupProgressPercent=70;
  } else if (boardMode == MODE_BUS) {
      progressBar("Initialising BusTimes interface",70);
      // Create a cleaned filter
      busdata.cleanFilter(locationFilter,locationCleanFilter,sizeof(locationFilter));
      startupProgressPercent=70;
  }

  button.reset();
}


void loop(void) {

  if (touchEnabled) button.updateTouchState();

  if (button.wasShortTapped()) {
    if (isSleeping) {
      if (NSEclockIsActive) NSEclockIsActive = false;
      else forcedAwake = true;
    } else {
      switchToNextMode();
    }
  } else if (button.wasLongTapped()) {
    actionTap(longPressAction);
  } else if (button.wasDoubleTapped()) {
    actionTap(doublePressAction);
  }

  if (millis()-lastTimeUpdate >= 100) {
    // Update the current time
    int prevSecond = timeinfo.tm_sec;
    if (getLocalTime(&timeinfo)) {
      sprintf(currentTime,"%02d:%02d:%02d",timeinfo.tm_hour,timeinfo.tm_min,timeinfo.tm_sec);
      lastTimeUpdate = millis();
      if (millis()>3888000000 && timeinfo.tm_hour==3) ESP.restart(); // Reboot every 45 days at 3am
      if (isSleeping && (useNSEclockForSleep || NSEclockIsActive) && prevSecond != timeinfo.tm_sec) drawNSEclock();  // Update the large clock
    }
  }

  // Check for firmware updates daily if enabled
  if (dailyUpdateCheck && !fetchInProgress && millis()>fwUpdateCheckTimer) {
    fwUpdateCheckTimer = millis() + 3300000 + random(600000); // check again in 55 to 65 mins
    if (timeinfo.tm_mday != prevUpdateCheckDay) {
      if (ghUpdate.getLatestRelease()==UPD_SUCCESS) {
        checkForFirmwareUpdate();
      }
      prevUpdateCheckDay = timeinfo.tm_mday;
    }
  }

  bool wasSleeping = isSleeping;
  isSleeping = isSnoozing();

  if (isSleeping && !useNSEclockForSleep && !NSEclockIsActive && millis()-screensaverTimer > SCREENSAVERINTERVAL) {       // If the "screensaver" is active, change the screen every 8 seconds
    drawSleepingScreen();
    screensaverTimer = millis();
  } else if (wasSleeping && !isSleeping) {
    // Exit sleep mode cleanly
    softResetBoard(MODE_LOADCONFIG);
  } else if (isSleeping && !wasSleeping && useNSEclockForSleep && !NSEclockIsActive) u8g2.setContrast(DIMMED_BRIGHTNESS);

  bool wasNightTime = isNightTime;
  isNightTime = isItNightTime();
  if (isNightTime != wasNightTime && !isSleeping) configDayNight();

  // WiFi Status icon
  if (WiFi.status() != WL_CONNECTED && wifiConnected) {
    wifiConnected=false;
    u8g2.setFont(NatRailSmall9);
    u8g2.drawStr(0,56,"\x7F");  // No Wifi Icon
    u8g2.updateDisplayArea(0,7,1,1);
  } else if (WiFi.status() == WL_CONNECTED && !wifiConnected) {
    wifiConnected=true;
    blankArea(0,57,5,7);
    u8g2.updateDisplayArea(0,7,1,1);
    updateMyUrl();  // in case our IP changed
  }

  // Force a manual reset if we've been disconnected for more than 10 secs
  if (WiFi.status() != WL_CONNECTED && millis() > lastWiFiReconnect+10000) {
    WiFi.disconnect();
    delay(100);
    WiFi.reconnect();
    lastWiFiReconnect=millis();
  }

  switch (boardMode) {
    case MODE_RAIL:
      departureBoardLoop();
      break;

    case MODE_TUBE:
      undergroundArrivalsLoop();
      break;

    case MODE_BUS:
      busDeparturesLoop();
      break;
  }

  if (manualUpdateCheck && !fetchInProgress) doManualOtaCheck();

  if (rssEnabled && boardMode != MODE_BUS && millis() > nextRssUpdate && !fetchInProgress && !isSleeping && wifiConnected) {
    // Start an RSS Update on Core 0
    fetchMode = FETCH_RSS;
    fetchInProgress = true;
    xTaskNotifyGive(fetchTaskHandle);
  }

  if (rssFetchComplete) {
    // Background fetch has completed
    rssFetchComplete = false;
    if (lastRssUpdateResult == UPD_SUCCESS) buildRssMessage();
  }

  if (weatherEnabled && millis()>nextWeatherUpdate && !fetchInProgress && locationLat && locationLon && !isSleeping && wifiConnected) {
    // Start a weather update on Core 0
    fetchMode = FETCH_WEATHER;
    fetchInProgress = true;
    xTaskNotifyGive(fetchTaskHandle);
  }

  if (weatherFetchComplete) {
    weatherFetchComplete = false;
    if (lastWeatherUpdateResult == UPD_SUCCESS) {
      strlcpy(weatherMsg,currentWeather.currentWeatherMessage,MAXWEATHERSIZE);
    } else {
      weatherMsg[0] = '\0';
    }
  }

  if (softResetNeeded && !fetchInProgress) {
    softResetNeeded=false;
    softResetBoard(MODE_LOADCONFIG);
  }

  if ((schedulerActive || (carouselActive && numCarouselSlots>1)) && !isSleeping && !fetchInProgress && millis() > nextSchedulerCheck) {
    int nowTime = getTimeInMinutes();
    if ((activeSlotEventTime < nextSlotEventTime && nowTime >= nextSlotEventTime) || (activeSlotEventTime > nextSlotEventTime && nowTime < activeSlotEventTime && nowTime >= nextSlotEventTime)) {
      if (carouselActive) currentCarouselSlot = (currentCarouselSlot + 1) % numCarouselSlots;
      softResetBoard(MODE_LOADCONFIG);
    }
    nextSchedulerCheck = millis() + 10000;  // ten seconds
  }

  if (testingDF) doDFPlayerTest();

}