/*
 * Departures Board / Matrix Departures Board / Departures Board +
 * (c) 2026 Gadec Software
 *
 * raildataXmlClient Library
 *
 * https://github.com/gadec-uk
 *
 * This work is licensed under Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International.
 * To view a copy of this license, visit https://creativecommons.org/licenses/by-nc-sa/4.0/
 */

#include <raildataXmlClient.h>
#include <xmlListener.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <cstring>

raildataXmlClient::raildataXmlClient(rdiStation *station, stnMessages *messages, sharedBufferSpace *sharedBuffer) : xStation(station), xMessages(messages), js(sharedBuffer) {
    firstDataLoad=true;
}

// Custom comparator function to compare time strings
bool raildataXmlClient::compareTimes(const rdiService& a, const rdiService& b) {
    // Convert time strings to integers for comparison
    int hour1, minute1, hour2, minute2;
    sscanf(a.sortTime, "%d:%d", &hour1, &minute1);
    sscanf(b.sortTime, "%d:%d", &hour2, &minute2);

    // Compare hours first
    if (hour1 != hour2) {
        // Fudge for rollover at midnight
        if (hour1 < 2 && hour2 > 20) return false;
        if (hour2 < 2 && hour1 > 20) return true;
        else return hour1 < hour2;
    }
    // If hours are equal, compare minutes
    return minute1 < minute2;
}

//
// This function obtains the SOAP host and api url from the given wsdlHost and wsdlAPI
//
int raildataXmlClient::init(const char *wsdlHost, const char *wsdlAPI)
{
    if (WDSLok) return UPD_SUCCESS; // Already loaded so just return success

    WiFiClientSecure httpsClient;
    httpsClient.setInsecure();
    httpsClient.setTimeout(8000);
    httpsClient.setConnectionTimeout(8000);

    int retryCounter=0; //retry counter
    while((!httpsClient.connect(wsdlHost, 443)) && (retryCounter < 10)){
        delay(100);
        retryCounter++;
    }
    if(retryCounter>=10) {
      return UPD_NO_RESPONSE;   // No response within 3s
    }

    httpsClient.print("GET " + String(wsdlAPI) + " HTTP/1.0\r\n" +
      "Host: " + String(wsdlHost) + "\r\n" +
      "Connection: close\r\n\r\n");

    retryCounter = 0;
    while(!httpsClient.available()) {
        delay(100);
        retryCounter++;
        if (retryCounter > 100) {
            httpsClient.stop();
            return UPD_TIMEOUT;     // Timeout after 10s
        }
    }

    while (httpsClient.connected() || httpsClient.available()) {
      String line = httpsClient.readStringUntil('\n');
      // check for success code...
      if (line.startsWith("HTTP")) {
        if (line.indexOf("200 OK") == -1) {
          httpsClient.stop();
          if (line.indexOf("401") > 0) {
            return UPD_UNAUTHORISED;
          } else if (line.indexOf("500") > 0) {
            return UPD_DATA_ERROR;
          } else {
            return UPD_HTTP_ERROR;
          }
        }
      }
      if (line == "\r") {
        // Headers received
        break;
      }
    }

    char c;
    unsigned long dataSendTimeout = millis() + 12000UL;
    loadingWDSL = true;
    xmlStreamingParser parser;
    parser.setListener(this);
    parser.reset();
    greatGrandParentTagName = "";
    grandParentTagName = "";
    parentTagName = "";
    tagName = "";
    tagLevel = 0;

    while((httpsClient.available() || httpsClient.connected()) && (millis() < dataSendTimeout)) {
      while (httpsClient.available()) {
        c = httpsClient.read();
        parser.parse(c);
      }
    }

    httpsClient.stop();
    loadingWDSL = false;

    if (soapURL.startsWith("https://")) {
      int delim = soapURL.indexOf("/",8);
      if (delim>0) {
        soapURL.substring(8,delim).toCharArray(soapHost,sizeof(soapHost));
        soapURL.substring(delim).toCharArray(soapAPI,sizeof(soapAPI));
        if (soapURL.substring(8,delim).endsWith(":443")) soapHost[strlen(soapHost)-4] = '\0';
        WDSLok = true;
        return UPD_SUCCESS;
      }
    }
    return UPD_DATA_ERROR;
}

//
// Function to remove HTML tags from a character array
//
void raildataXmlClient::removeHtmlTags(char* input) {
    bool inTag = false;
    char* output = input; // Output pointer

    for (char* p = input; *p; ++p) {
        if (*p == '<') {
            inTag = true;
        } else if (*p == '>') {
            inTag = false;
        } else if (!inTag) {
            *output++ = *p; // Copy non-tag characters
        }
    }

    *output = '\0';
}

//
// Function to replace occurrences of a word or phrase in a character array
//
void raildataXmlClient::replaceWord(char* input, size_t inputSize, const char* target, const char* replacement) {
    if (!input || !target || !replacement || inputSize == 0) {
        return;
    }

    size_t targetLen = strlen(target);
    if (targetLen == 0) {
        return; // Prevents infinite loop on empty target
    }

    size_t replLen = strlen(replacement);
    size_t inputLen = strlen(input);

    // Count target occurrences to compute required memory
    size_t matchCount = 0;
    const char* countPos = strstr(input, target);
    while (countPos) {
        matchCount++;
        countPos = strstr(countPos + targetLen, target);
    }

    if (matchCount == 0) {
        return; // No work needed
    }

    // Calculate target string length after replacement
    size_t requiredLen = inputLen;
    if (replLen > targetLen) {
        requiredLen += matchCount * (replLen - targetLen);
    } else {
        requiredLen -= matchCount * (targetLen - replLen);
    }

    // Verify final size + null terminator ('\0') fits within allocated memory
    if (requiredLen + 1 > inputSize) {
        return; // Would overflow: perform no changes
    }

    // Perform replacements safely in-place
    char* pos = strstr(input, target);
    while (pos) {
        size_t tailLen = strlen(pos + targetLen);

        // Shift remaining string including trailing '\0'
        memmove(pos + replLen, pos + targetLen, tailLen + 1);

        // Copy replacement into target position
        memcpy(pos, replacement, replLen);

        // Advance search position past the replacement
        pos = strstr(pos + replLen, target);
    }
}

//
// Function to prune messages from the point at which a word or phrase is found
//
void raildataXmlClient::pruneFromPhrase(char* input, const char* target) {
    // Find the first occurance of the target word or phrase
    char* pos = strstr(input,target);
    // If found, prune from here
    if (pos) input[pos - input] = '\0';
}

//
// Function to ensure there's one and only one fullstop at the end of messages.
//
void raildataXmlClient::fixFullStop(char *input) {
    if (input[0]) {
        while (input[0] && (input[strlen(input)-1] == '.' || input[strlen(input)-1] == ' ')) input[strlen(input)-1] = '\0'; // Remove all trailing full stops
        if (strlen(input) < MAXMESSAGESIZE-1) strcat(input,".");  // Add a single fullstop
    }
}

// Trim leading and trailing spaces in-place
void raildataXmlClient::trim(char* &start, char* &end) {
  while (start <= end && isspace(*start)) start++;
  while (end >= start && isspace(*end)) end--;
}

// Compare strings case-insensitively
bool raildataXmlClient::equalsIgnoreCase(const char* a, int a_len, const char* b) {
  for (int i=0;i<a_len;++i) {
    if (tolower(a[i]) != tolower(b[i])) return false;
  }
  return b[a_len] == '\0';
}

// Check if the service is in the filter list (if there is one)
bool raildataXmlClient::serviceMatchesFilter(const char* filter, const char* serviceId) {
  if (filter == nullptr || filter[0] == '\0') return true; // empty filter = match all

  const char* start = filter;
  const char* ptr = filter;

  while (true) {
    if (*ptr == ',' || *ptr == '\0') {
      const char* end = ptr - 1;
      char* trimStart = const_cast<char*>(start);
      char* trimEnd   = const_cast<char*>(end);
      trim(trimStart, trimEnd);
      int len = trimEnd - trimStart + 1;
      if (len > 0 && equalsIgnoreCase(trimStart, len, serviceId)) {
        return true;
      }
      if (*ptr == '\0') break;
      ptr++;
      start = ptr;
    } else {
      ptr++;
    }
  }

  return false;
}

void raildataXmlClient::cleanFilter(const char* rawFilter, char* cleanedFilter, size_t maxLen) {
    if (!rawFilter || rawFilter[0] == '\0') {
        if (maxLen > 0) cleanedFilter[0] = '\0';
        return;
    }

    size_t j = 0;
    const char* ptr = rawFilter;

    while (*ptr != '\0' && j < maxLen - 1) {
        if (*ptr == ',') {
            cleanedFilter[j++] = ',';
            ptr++;
            continue;
        }
        if (!isspace(*ptr)) {
            cleanedFilter[j++] = tolower(*ptr);
        }
        ptr++;
    }

    cleanedFilter[j] = '\0';
    return;
}

bool raildataXmlClient::getCrsCode(const char *callingList, const char *crsList, const char *viaSearchLocation, char *crs) {
    if (!callingList || !crsList || !viaSearchLocation || !crs) {
        if (crs) crs[0] = '\0';
        return false;
    }

    char searchLocation[MAXLOCATIONSIZE];
    strlcpy(searchLocation,viaSearchLocation,MAXLOCATIONSIZE);
    replaceWord(searchLocation,MAXLOCATIONSIZE,"Jn.","Junction");

    crs[0] = '\0'; // Default to empty string if not found

    size_t searchLen = strlen(searchLocation);
    int targetIndex = -1;
    int currentIndex = 0;

    // Find the index of searchLocation in callingList
    const char *p = callingList;
    while (*p != '\0') {
        while (*p == ' ' || *p == ',') p++;
        if (*p == '\0') break;

        const char *nameStart = p;

        // Read until time bracket '(' or next comma
        while (*p != '\0' && *p != '\x9A' && *p != '\x9B' && *p != ',') {
            p++;
        }
        const char *nameEnd = p;

        // Trim extracted station name
        while (nameEnd > nameStart && *(nameEnd - 1) == ' ') {
            nameEnd--;
        }

        size_t nameLen = nameEnd - nameStart;

        // Check for exact match with searchLocation
        if (nameLen == searchLen && strncmp(nameStart, searchLocation, nameLen) == 0) {
            targetIndex = currentIndex;
            break;
        }

        // Advance pointer past the current item (skip past bracketed time)
        while (*p != '\0' && *p != ',') {
            p++;
        }
        if (*p == ',') p++;

        currentIndex++;
    }

    if (targetIndex < 0) return false; // Location not found

    // Extract the corresponding CRS code at targetIndex
    p = crsList;
    currentIndex = 0;

    while (*p != '\0') {
        while (*p == ' ' || *p == ',') p++;
        if (*p == '\0') break;

        const char *codeStart = p;
        while (*p != '\0' && *p != ',' && *p != ' ') {
            p++;
        }
        const char *codeEnd = p;

        if (currentIndex == targetIndex) {
            size_t len = codeEnd - codeStart;
            if (len > 0) {
                strncpy(crs, codeStart, len);
                crs[len] = '\0';
            }
            return true;
        }

        while (*p != '\0' && *p != ',') p++;
        if (*p == ',') p++;

        currentIndex++;
    }

    return false;
}

bool raildataXmlClient::split_location(const char* src, const char* joiner, char* left, char* right) {
    if (!src || !joiner || !left || !right) return false;

    // Find joiner substring
    const char* pos = std::strstr(src, joiner);
    if (!pos) return false;   // joiner not found

    // Copy first location
    size_t left_len = pos - src;
    if (left_len >= MAXLOCATIONSIZE) left_len = MAXLOCATIONSIZE - 1;
    std::memcpy(left, src, left_len);
    left[left_len] = '\0';

    // Copy right part (skip joiner)
    const char* right_start = pos + std::strlen(joiner);
    std::strncpy(right, right_start, MAXLOCATIONSIZE - 1);
    right[MAXLOCATIONSIZE - 1] = '\0';

    // Trim both sides
    trimSpaces(left);
    trimSpaces(right);

    return true;
}


//
// Fetches the Departure Board data from the SOAP API
//
int raildataXmlClient::fetchDepartures(rdStation *station, stnMessages *messages, const char *crsCode, const char *customToken, int numRows, bool includeBusServices, const char *callingCrsCode, const char *platforms, int timeOffset, bool fetchLastSeen, bool includeServiceMessages, bool includeCallingTimes) {

    unsigned long perfTimer=millis();
    bool bChunked = false;
    js->lastResultMessage[0] = '\0';

    // Reset the counters
    xStation->numServices=0;
    xMessages->numMessages=0;
    xStation->platformAvailable=false;
    addedStopLocation = false;
    numStoppingPoints = 0;
    endCAL = nullptr;
    prevEndCAL = nullptr;
    endCALcrs = nullptr;
    addCallingTimes = includeCallingTimes;
    strcpy(xStation->location,"");

    for (int i=0;i<MAXBOARDSERVICES;++i) {
        strcpy(xStation->service[i].sTime,"");
        strcpy(xStation->service[i].destination,"");
        strcpy(xStation->service[i].destinationCrs,"");
        strcpy(xStation->service[i].via,"");
        strcpy(xStation->service[i].viaCrs,"");
        strcpy(xStation->service[i].viaCrs2,"");
        strcpy(xStation->service[i].origin,"");
        strcpy(xStation->service[i].originCrs,"");
        strcpy(xStation->service[i].etd,"");
        strcpy(xStation->service[i].platform,"");
        strcpy(xStation->service[i].opco,"");
        strcpy(xStation->service[i].opcoId,"");
        strcpy(xStation->service[i].calling,"");
        strcpy(xStation->service[i].callingCrs,"");
        strcpy(xStation->service[i].serviceMessage,"");
        strcpy(xStation->service[i].serviceID,"");
        xStation->service[i].trainLength=0;
        xStation->service[i].classesAvailable=0;
        xStation->service[i].serviceType=0;
        xStation->service[i].isCancelled=false;
        xStation->service[i].isDelayed=false;
        xStation->service[i].atPlatform=false;
        for (int j=0;j<MAXCOACHESPERSERVICE;++j) {
            strcpy(xStation->service[i].coach[j].number,"");
            xStation->service[i].coach[j].data = 0;
        }
    }
    for (int i=0;i<MAXBOARDMESSAGES;++i) strcpy(xMessages->messages[i],"");
    id=-1;
    coaches=0;
    coachID=0;
    stcp[0] = '\0';

    WiFiClientSecure httpsClient;
    httpsClient.setInsecure();
    httpsClient.setTimeout(8000);
    httpsClient.setConnectionTimeout(8000);

    int retryCounter=0; //retry counter
    while((!httpsClient.connect(soapHost, 443)) && (retryCounter < 10)) {
        delay(100);
        retryCounter++;
    }
    if(retryCounter>=10) {
        strcpy(js->lastResultMessage,"Error: Connect timed out");
        return UPD_NO_RESPONSE;
    }

    int reqRows = MAXBOARDSERVICES;
    if (platforms[0]) reqRows = 10;   // Request maximum services if we're filtering platforms
    String data = "<soap-env:Envelope xmlns:soap-env=\"http://schemas.xmlsoap.org/soap/envelope/\"><soap-env:Header><ns0:AccessToken xmlns:ns0=\"http://thalesgroup.com/RTTI/2013-11-28/Token/types\"><ns0:TokenValue>";
    data += String(customToken) + "</ns0:TokenValue></ns0:AccessToken></soap-env:Header><soap-env:Body><ns0:GetDepBoardWithDetailsRequest xmlns:ns0=\"http://thalesgroup.com/RTTI/2021-11-01/ldb/\"><ns0:numRows>" + String(reqRows) + "</ns0:numRows><ns0:crs>";
    data += String(crsCode) + "</ns0:crs>";
    if (callingCrsCode[0]) {
        data += "<ns0:filterCrs>" + String(callingCrsCode) + "</ns0:filterCrs><ns0:filterType>to</ns0:filterType>";
    }
    if (timeOffset) data += "<ns0:timeOffset>" + String(timeOffset) + "</ns0:timeOffset>";
    data += "</ns0:GetDepBoardWithDetailsRequest></soap-env:Body></soap-env:Envelope>";

    httpsClient.print("POST " + String(soapAPI) + " HTTP/1.1\r\n" +
      "Host: " + String(soapHost) + "\r\n" +
      "Content-Type: text/xml;charset=UTF-8\r\n" +
      "Connection: close\r\n" +
      "Content-Length: " + String(data.length()) + "\r\n\r\n" +
      data + "\r\n\r\n");

    retryCounter = 0;
    while(!httpsClient.available()) {
        delay(100);
        retryCounter++;
        if (retryCounter >= 80) {
            httpsClient.stop();
            strcpy(js->lastResultMessage,"Error: GET timed out");
            return UPD_TIMEOUT;     // No response within 8s
        }
    }

    unsigned long dataSendTimeout = millis() + 1000UL;
    while((httpsClient.available() || httpsClient.connected()) && (millis() < dataSendTimeout)) {
        String line = httpsClient.readStringUntil('\n');
        // check for success code...
        if (line.startsWith("HTTP")) {
            if (line.indexOf("200 OK") == -1) {
                httpsClient.stop();
                strlcpy(js->lastResultMessage,line.c_str(),sizeof(js->lastResultMessage));
                if (line.indexOf("401") > 0) {
                    return UPD_UNAUTHORISED;
                } else if (line.indexOf("500") > 0) {
                    return UPD_DATA_ERROR;
                } else {
                    return UPD_HTTP_ERROR;
                }
            }
        } else if (line.startsWith("Transfer-Encoding:") && line.indexOf("chunked") >= 0) bChunked=true;
        if (line == "\r") {
            // Headers received
            break;
        }
        delay(1);
    }

    xmlStreamingParser parser;
    parser.setListener(this);
    parser.reset();
    greatGrandParentTagName = "";
    grandParentTagName = "";
    parentTagName = "";
    tagName = "";
    tagLevel = 0;
    loadingWDSL = false;
    fetchingDepartures = true;
    long dataReceived = 0;
    if (platforms[0]) {
        filterPlatforms = true;
        strcpy(platformFilter,platforms);
    } else {
        filterPlatforms = false;
        strcpy(platformFilter,"");
    }
    keepRoute=false;

    char c;
    dataSendTimeout = millis() + 12000UL;
    perfTimer=millis(); // Reset the data load timer
    while((httpsClient.available() || httpsClient.connected()) && (millis() < dataSendTimeout)) {
        while (httpsClient.available()) {
            c = httpsClient.read();
            parser.parse(c);
            dataReceived++;
        }
        delay(5);
    }

    httpsClient.stop();
    if (millis() >= dataSendTimeout) {
        sprintf(js->lastResultMessage,"Error: Timeout after %d bytes [%d svcs]",dataReceived,xStation->numServices);
        return UPD_TIMEOUT;
    }

    if (!xStation->location[0]) {
        // We didn't get a location back so probably failed
        strcpy(js->lastResultMessage,"Error: Incomplete data (no location)");
        return UPD_DATA_ERROR;
    }
    if (filterPlatforms && !keepRoute && xStation->numServices) xStation->numServices--;   // Last route added needs filtering out
    else {
        // If there are multiple stopping points, insert the "and" prior to the final destination
        if (numStoppingPoints>1 && endCAL != nullptr && strlen(xStation->service[xStation->numServices-1].calling) + 4 < sizeof(xStation->service[0].calling)) {
            size_t tailLen = strlen(endCAL + 2) + 1;
            memmove(endCAL + 5, endCAL + 2, tailLen);
            memcpy(endCAL, " and ", 5);
        } else if (numStoppingPoints==1 && strlen(xStation->service[id].calling) + 5 < sizeof(xStation->service[0].calling)) {
            strcat(xStation->service[id].calling, " only");
        }
    }
    if (!includeBusServices) {
        // Go through and delete any bus services
        int i=0;
        while (i<xStation->numServices) {
            // Remove any bus services
            if (xStation->service[i].serviceType == BUS) deleteService(i);
            else i++;
        }
    }

    // Get the sort times (scheduled or estimated if present)
    for (int i=0;i<xStation->numServices;++i) {
        if (isdigit(xStation->service[i].etd[0]) && strlen(xStation->service[i].etd) == 5) {
            strcpy(xStation->service[i].sortTime,xStation->service[i].etd);
        } else {
            strcpy(xStation->service[i].sortTime,xStation->service[i].sTime);
        }
    }

    // Sort the services by actual departure time
    size_t arraySize = xStation->numServices;
    std::sort(xStation->service, xStation->service+arraySize,compareTimes);

    int bottomOfList = xStation->numServices;
    struct tm nowtime;
    getLocalTime(&nowtime);
    char timenow[6];
    sprintf(timenow,"%02d:%02d",nowtime.tm_hour,nowtime.tm_min);

    for (int i=0;i<xStation->numServices;++i) {
        xStation->service[i].sortOrder = i;
        if ((xStation->service[i].isCancelled || strcmp(xStation->service[i].etd,"Delayed")==0) && (timeDiff(xStation->service[i].sortTime,timenow) < -1)) {
            xStation->service[i].sortOrder = bottomOfList++;
        }
    }

    // Resort the services
    std::sort(xStation->service, xStation->service + arraySize, [](const auto& a, const auto& b) {
        return a.sortOrder < b.sortOrder;
    });

    // Handle getting last seen location from GetServiceDetails api
    if (fetchLastSeen && xStation->numServices && xStation->service[0].serviceID[0] && strcmp(xStation->location,xStation->service[0].origin)) {
        getServiceDetails(xStation->service[0].serviceID, customToken);
    } else {
        if (strlen(xStation->service[0].calling)+1 < MAXCALLINGSIZE) strcat(xStation->service[0].calling,".");
    }

    // Do we want service messages?
    if (!includeServiceMessages) xMessages->numMessages=0;

    sanitiseData();
    // Check if there's a via destination and we need to find the crs (for speech)
    if (xStation->service[0].via[0]) {
        bool decodedVia = getCrsCode(xStation->service[0].calling,xStation->service[0].callingCrs,&xStation->service[0].via[4],xStation->service[0].viaCrs);
        if (!decodedVia) {
            // Didn't find a straight match, so look for a &
            char leftLocation[MAXLOCATIONSIZE];
            char rightLocation[MAXLOCATIONSIZE];
            if (split_location(&xStation->service[0].via[4], "&", leftLocation, rightLocation)) {
                // Try and get the CRS codes
                decodedVia = getCrsCode(xStation->service[0].calling,xStation->service[0].callingCrs,leftLocation,xStation->service[0].viaCrs);
                decodedVia = (decodedVia && getCrsCode(xStation->service[0].calling,xStation->service[0].callingCrs,rightLocation,xStation->service[0].viaCrs2));
            }
            // If still failed, try looking for and
            if (!decodedVia) {
                if (split_location(&xStation->service[0].via[4], "and", leftLocation, rightLocation)) {
                    // Try and get the CRS codes
                    decodedVia = getCrsCode(xStation->service[0].calling,xStation->service[0].callingCrs,leftLocation,xStation->service[0].viaCrs);
                    decodedVia = (decodedVia && getCrsCode(xStation->service[0].calling,xStation->service[0].callingCrs,rightLocation,xStation->service[0].viaCrs2));
                }
            }
        }
        if (!decodedVia) {
            xStation->service[0].viaCrs[0] = '\0';
            xStation->service[0].viaCrs2[0] = '\0';
        }
    }

    bool noUpdate = true;
    bool secondaryChange = true;
    if (!firstDataLoad) {
        // Check for any changes
        if (messages->numMessages != xMessages->numMessages || station->numServices != xStation->numServices || station->platformAvailable != xStation->platformAvailable || strcmp(station->location,xStation->location)) {
            noUpdate=false;
            secondaryChange = false;
        }
        else {
            for (int i=0;i<xMessages->numMessages;++i) {
                if (strcmp(messages->messages[i],xMessages->messages[i])) {
                    noUpdate=false;
                    break;
                }
            }
            if (strcmp(station->calling,xStation->service[0].calling)) noUpdate=false;
            for (int i=0;i<xStation->numServices;++i) {
                if (strcmp(station->service[i].sTime, xStation->service[i].sTime) || strcmp(station->service[i].destination, xStation->service[i].destination) || strcmp(station->service[i].via, xStation->service[i].via) || strcmp(station->service[i].etd, xStation->service[i].etd) || strcmp(station->service[i].platform, xStation->service[i].platform)) {
                    noUpdate=false;
                    if (i==0 && (strcmp(station->service[i].destination, xStation->service[i].destination) || strcmp(station->service[i].via, xStation->service[i].via))) secondaryChange = false;
                    break;
                }
                if (station->service[i].isCancelled != xStation->service[i].isCancelled || station->service[i].isDelayed != xStation->service[i].isDelayed || station->service[i].trainLength != xStation->service[i].trainLength || station->service[i].classesAvailable != xStation->service[i].classesAvailable || station->service[i].serviceType != xStation->service[i].serviceType) {
                    noUpdate=false;
                    if (i==0) secondaryChange = false;
                    break;
                }
            }
        }
    } else {
        firstDataLoad=false;
        noUpdate=false;
        secondaryChange=false;
    }

    UBaseType_t uxHighWaterMark = uxTaskGetStackHighWaterMark(NULL);
    if (noUpdate) {
        sprintf(js->lastResultMessage+strlen(js->lastResultMessage),"[DB] OK: NC D:%d T:%d S:%d %s",dataReceived,millis()-perfTimer,uxHighWaterMark,bChunked?"C!":"");
        return UPD_NO_CHANGE;
    } else {
        if (secondaryChange) {
            sprintf(js->lastResultMessage+strlen(js->lastResultMessage),"[DB] OK: SC D:%d T:%d S:%d %s",dataReceived,millis()-perfTimer,uxHighWaterMark,bChunked?"C!":"");
            return UPD_SEC_CHANGE;
        } else {
            sprintf(js->lastResultMessage+strlen(js->lastResultMessage),"[DB] OK: UP D:%d T:%d S:%d %s",dataReceived,millis()-perfTimer,uxHighWaterMark,bChunked?"C!":"");
            return UPD_SUCCESS;
        }
    }
}

void raildataXmlClient::loadDepartures(rdStation *station, stnMessages *messages) {
    // copy everything back to the caller's structure
    messages->numMessages = xMessages->numMessages;
    station->numServices = xStation->numServices;
    strcpy(station->location,xStation->location);
    station->platformAvailable = xStation->platformAvailable;
    for (int i=0;i<xMessages->numMessages;++i) strcpy(messages->messages[i],xMessages->messages[i]);
    for (int i=0;i<xStation->numServices;++i) {
        strcpy(station->service[i].sTime, xStation->service[i].sTime);
        strcpy(station->service[i].destination, xStation->service[i].destination);
        strcpy(station->service[i].destinationCrs, xStation->service[i].destinationCrs);
        strcpy(station->service[i].via, xStation->service[i].via);
        strcpy(station->service[i].viaCrs, xStation->service[i].viaCrs);
        strcpy(station->service[i].viaCrs2, xStation->service[i].viaCrs2);
        strcpy(station->service[i].etd, xStation->service[i].etd);
        strcpy(station->service[i].platform, xStation->service[i].platform);
        station->service[i].isCancelled = xStation->service[i].isCancelled;
        station->service[i].isDelayed = xStation->service[i].isDelayed;
        station->service[i].trainLength = xStation->service[i].trainLength;
        station->service[i].classesAvailable = xStation->service[i].classesAvailable;
        strcpy(station->service[i].opco, xStation->service[i].opco);
        strcpy(station->service[i].opcoId, xStation->service[i].opcoId);
        strcpy(station->service[i].serviceId, xStation->service[i].serviceID);
        station->service[i].serviceType = xStation->service[i].serviceType;
        station->service[i].atPlatform = xStation->service[i].atPlatform;
    }
    if (xStation->numServices) {
        strcpy(station->calling,xStation->service[0].calling);
        strcpy(station->callingCrs,xStation->service[0].callingCrs);
        strcpy(station->origin,xStation->service[0].origin);
        strcpy(station->originCrs,xStation->service[0].originCrs);
        strcpy(station->serviceMessage,xStation->service[0].serviceMessage);
        for (int i=0;i<MAXCOACHESPERSERVICE;++i) {
            strcpy(station->coach[i].number,xStation->service[0].coach[i].number);
            station->coach[i].data = xStation->service[0].coach[i].data;
        }
    }
}

int raildataXmlClient::getServiceDetails(const char *serviceID, const char *customToken) {

    unsigned long perfTimer=millis();
    bool bChunked = false;
    js->lastResultMessage[0] = '\0';
    // Use a spare char buffer space for the last report temporary text
    xStation->service[1].calling[0] = '\0';
    serviceArrived = false;

    // Reset the counters
    WiFiClientSecure httpsClient;
    httpsClient.setInsecure();
    httpsClient.setTimeout(8000);
    httpsClient.setConnectionTimeout(8000);

    int retryCounter=0; //retry counter
    while((!httpsClient.connect(soapHost, 443)) && (retryCounter < 10)) {
        delay(100);
        retryCounter++;
    }
    if(retryCounter>=10) {
        strcpy(js->lastResultMessage,"[SD] Connect Timeout");
        return UPD_NO_RESPONSE;
    }

    String data = "<soap-env:Envelope xmlns:soap-env=\"http://schemas.xmlsoap.org/soap/envelope/\"><soap-env:Header><ns0:AccessToken xmlns:ns0=\"http://thalesgroup.com/RTTI/2013-11-28/Token/types\"><ns0:TokenValue>";
    data += String(customToken) + "</ns0:TokenValue></ns0:AccessToken></soap-env:Header><soap-env:Body><ns0:GetServiceDetailsRequest xmlns:ns0=\"http://thalesgroup.com/RTTI/2021-11-01/ldb/\"><ns0:serviceID>";
    data += String(serviceID) + "</ns0:serviceID></ns0:GetServiceDetailsRequest></soap-env:Body></soap-env:Envelope>";

    httpsClient.print("POST " + String(soapAPI) + " HTTP/1.1\r\n" +
      "Host: " + String(soapHost) + "\r\n" +
      "Content-Type: text/xml;charset=UTF-8\r\n" +
      "Connection: close\r\n" +
      "Content-Length: " + String(data.length()) + "\r\n\r\n" +
      data + "\r\n\r\n");

    retryCounter = 0;
    while(!httpsClient.available()) {
        delay(100);
        retryCounter++;
        if (retryCounter >= 80) {
            httpsClient.stop();
            strcpy(js->lastResultMessage,"[SD] GET Timeout");
            return UPD_TIMEOUT;     // No response within 8s
        }
    }

    unsigned long dataSendTimeout = millis() + 1000UL;
    while((httpsClient.available() || httpsClient.connected()) && (millis() < dataSendTimeout)) {
        String line = httpsClient.readStringUntil('\n');
        // check for success code...
        if (line.startsWith("HTTP")) {
            if (line.indexOf("200 OK") == -1) {
                httpsClient.stop();
                if (line.indexOf("401") > 0) {
                    strcpy(js->lastResultMessage,"[SD] 401 Unauthorised ");
                    return UPD_UNAUTHORISED;
                } else if (line.indexOf("500") > 0) {
                    strcpy(js->lastResultMessage,"[SD] 500 Data Error ");
                    return UPD_DATA_ERROR;
                } else {
                    sprintf(js->lastResultMessage,"[SD] HTTP Error %.3s ",line);
                    return UPD_HTTP_ERROR;
                }
            }
        } else if (line.startsWith("Transfer-Encoding:") && line.indexOf("chunked") >= 0) bChunked=true;
        if (line == "\r") {
            // Headers received
            break;
        }
        delay(1);
    }

    xmlStreamingParser parser;
    parser.setListener(this);
    parser.reset();
    greatGrandParentTagName = "";
    grandParentTagName = "";
    parentTagName = "";
    tagName = "";
    tagLevel = 0;
    loadingWDSL = false;
    fetchingDepartures = false;
    long dataReceived = 0;
    lastLocation.actualTime[0]='\0';
    lastLocation.location[0]='\0';
    lastLocation.scheduledTime[0]='\0';
    thisLocation.actualTime[0]='\0';
    thisLocation.location[0]='\0';
    thisLocation.scheduledTime[0]='\0';

    char c;
    dataSendTimeout = millis() + 12000UL;
    perfTimer=millis(); // Reset the data load timer
    while((httpsClient.available() || httpsClient.connected()) && (millis() < dataSendTimeout)) {
        while (httpsClient.available()) {
            c = httpsClient.read();
            parser.parse(c);
            dataReceived++;
        }
        delay(5);
    }

    httpsClient.stop();

    if (millis() >= dataSendTimeout) {
        sprintf(js->lastResultMessage,"[SD] Data timeout %d ",dataReceived);
        return UPD_TIMEOUT;
    }

    // Handle possible last location
    if (thisLocation.actualTime[0]) {
        strcpy(lastLocation.location,thisLocation.location);
        strcpy(lastLocation.actualTime,thisLocation.actualTime);
        strcpy(lastLocation.scheduledTime,thisLocation.scheduledTime);
    }

    if (serviceArrived) {
        xStation->service[0].atPlatform = true;
        if (xStation->service[0].platform[0]) sprintf(xStation->service[1].calling,".  Currently at platform %s.",xStation->service[0].platform);
        else strcpy(xStation->service[1].calling,".  Currently at platform.");
        if ((strlen(xStation->service[0].calling) + strlen(xStation->service[1].calling)) < MAXCALLINGSIZE) {
            strcat(xStation->service[0].calling, xStation->service[1].calling);
        }
    } else if (lastLocation.location[0] && lastLocation.actualTime[0] && lastLocation.scheduledTime[0]) {
        sprintf(xStation->service[1].calling,".  Last seen at %s",lastLocation.location);
        if (strcmp(lastLocation.actualTime,"On ti")==0) {
            sprintf(xStation->service[1].calling + strlen(xStation->service[1].calling)," \x9A%s\x9C, on time.",lastLocation.scheduledTime);
        } else if (isdigit(lastLocation.actualTime[0]) && isdigit(lastLocation.scheduledTime[0])) {
            int offMins = timeDiff(lastLocation.scheduledTime,lastLocation.actualTime);
            sprintf(xStation->service[1].calling + strlen(xStation->service[1].calling)," \x9B%s\x9C, %d %s %s.",lastLocation.actualTime, abs(offMins), abs(offMins)==1?"min":"mins", offMins>0?"early":"late");
        }
        if ((strlen(xStation->service[0].calling) + strlen(xStation->service[1].calling)) < MAXCALLINGSIZE) {
            strcat(xStation->service[0].calling, xStation->service[1].calling);
        }
    } else {
        if (strlen(xStation->service[0].calling)+1 < MAXCALLINGSIZE) strcat(xStation->service[0].calling,".");
    }

    sprintf(js->lastResultMessage,"[SD] OK: D:%d T:%d ",dataReceived,millis()-perfTimer);
    return UPD_SUCCESS;
}

void raildataXmlClient::deleteService(int x) {

  if (x==xStation->numServices-1) {
    // it's the last one so just reduce the count by one
    xStation->numServices--;
    return;
  }
  // shuffle the other services down
  for (int i=x;i<xStation->numServices-1;++i) {
    xStation->service[i] = xStation->service[i+1];
  }
  xStation->numServices--;
}

int raildataXmlClient::timeDiff(const char *scheduled, const char *actual) {
    int h_scheduled, m_scheduled;
    int h_actual, m_actual;

    sscanf(scheduled, "%d:%d", &h_scheduled, &m_scheduled);
    sscanf(actual, "%d:%d", &h_actual, &m_actual);

    int mins_scheduled = (h_scheduled * 60) + m_scheduled;
    int mins_actual = (h_actual * 60) + m_actual;
    int diff = mins_scheduled - mins_actual;

    // Handle midnight wrap-around
    if (diff > 720) diff -= 1440;
    else if (diff < -720) diff += 1440;

    return diff;
}

void raildataXmlClient::sanitiseData() {


  int i=0;
  while (i<xStation->numServices) {
    // Remove any services that are missing destinations/std/etd
    if (!xStation->service[i].destination[0] || !xStation->service[i].etd[0] || !xStation->service[i].sTime[0]) deleteService(i);
    else i++;
  }

  removeHtmlTags(xStation->location);
  replaceWord(xStation->location,MAXLOCATIONSIZE,"&amp;","&");

  for (int i=0;i<xStation->numServices;++i) {
    // first change any &lt; &gt;
    removeHtmlTags(xStation->service[i].destination);
    replaceWord(xStation->service[i].destination,MAXLOCATIONSIZE,"&amp;","&");
    removeHtmlTags(xStation->service[i].via);
    replaceWord(xStation->service[i].via,MAXLOCATIONSIZE,"&amp;","&");
    if (i==0) {
        removeHtmlTags(xStation->service[i].calling);
        replaceWord(xStation->service[i].calling,MAXCALLINGSIZE,"&amp;","&");
        removeHtmlTags(xStation->service[i].opco);
        replaceWord(xStation->service[i].opco,MAXOPCOSIZE,"&amp;","&");
        removeHtmlTags(xStation->service[i].origin);
        replaceWord(xStation->service[i].origin,MAXLOCATIONSIZE,"&amp;","&");
        removeHtmlTags(xStation->service[i].serviceMessage);
        replaceWord(xStation->service[i].serviceMessage,MAXMESSAGESIZE,"&amp;","&");
        replaceWord(xStation->service[i].serviceMessage,MAXMESSAGESIZE,"&quot;","\"");
        fixFullStop(xStation->service[i].serviceMessage);
    }
  }

  for (int i=0;i<xMessages->numMessages;++i) {
    // Remove all non printing characters from messages...
    int j=0;
    for (int x=0; xMessages->messages[i][x] != '\0'; ++x) {
        if (isprint(xMessages->messages[i][x])) {
            xMessages->messages[i][j] = xMessages->messages[i][x];
            ++j;
        } else if (xMessages->messages[i][x] == '\n') {
            xMessages->messages[i][j] = ' ';
            ++j;
        }
    }
    xMessages->messages[i][j] = '\0';
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"&lt;","<");
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"&gt;",">");
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"<p>","");
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"</p>"," ");
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"<br>"," ");
    removeHtmlTags(xMessages->messages[i]);
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"&amp;nbsp;"," "); // Darwin bug
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"&amp;amp;","&"); // Darwin bug
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"&nbsp;"," ");
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"&amp;","&");
    replaceWord(xMessages->messages[i],MAXMESSAGESIZE,"&quot;","\"");

    // Remove unwanted text at the end of service messages...
    pruneFromPhrase(xMessages->messages[i],"More details ");
    pruneFromPhrase(xMessages->messages[i],"Latest information ");
    pruneFromPhrase(xMessages->messages[i],"Further information ");
    pruneFromPhrase(xMessages->messages[i],"More information ");
    trimSpaces(xMessages->messages[i]);

    fixFullStop(xMessages->messages[i]);
  }
}

void raildataXmlClient::trimSpaces(char *text) {
    if (!text) return;

    char *read = text;
    char *write = text;
    char *last_non_space = nullptr;

    // Skip leading whitespace
    while (std::isspace(static_cast<unsigned char>(*read))) {
        read++;
    }

    // Shift characters to the left and track the last non-space character
    while (*read != '\0') {
        *write = *read;
        if (!std::isspace(static_cast<unsigned char>(*write))) {
            last_non_space = write;
        }
        write++;
        read++;
    }

    // Null-terminate the string
    if (last_non_space) {
        *(last_non_space + 1) = '\0';
    } else {
        // The string was entirely whitespace or empty
        *text = '\0';
    }
}

void raildataXmlClient::startTag(const char *tag)
{
    tagLevel++;
    greatGrandParentTagName = grandParentTagName;
    grandParentTagName = parentTagName;
    parentTagName = tagName;
    tagName = String(tag);
    tagPath = grandParentTagName + "/" + parentTagName + "/" + tagName;
}

void raildataXmlClient::endTag(const char *tag)
{
    if (tagLevel == 10 && tagName == "lt7:coach") coachID++;
    tagLevel--;
    tagName = parentTagName;
    parentTagName=grandParentTagName;
    grandParentTagName=greatGrandParentTagName;
    greatGrandParentTagName="??";
}

void raildataXmlClient::parameter(const char *param)
{
}

void raildataXmlClient::value(const char *value)
{
    if (loadingWDSL) return;

    if (fetchingDepartures) {

        if (tagLevel<6 || tagLevel==9 || tagLevel>11) return;

        if (tagLevel == 11 && tagPath.endsWith("callingPoint/lt8:locationName")) {
            // Save the current position of the end of the calling list
            prevEndCAL = endCAL;
            endCAL = xStation->service[id].calling + strlen(xStation->service[id].calling);
            endCALcrs = xStation->service[id].callingCrs + strlen(xStation->service[id].callingCrs);
            catPos = 0;
            // Check if there's room to add another stopping point
            if ((strlen(xStation->service[id].calling) + strlen(value) + 13) < sizeof(xStation->service[0].calling)) {
                // Add the calling point, add a comma prefix if this isn't the first one
                if (xStation->service[id].calling[0]) {
                    strcat(xStation->service[id].calling,", ");
                    strcat(xStation->service[id].callingCrs,",");
                }
                strcat(xStation->service[id].calling,value);
                addedStopLocation = true;
                numStoppingPoints++;
                catPos = strlen(xStation->service[id].calling); // save position of time
            }
            return;
        } else if (tagLevel == 11 && tagPath.endsWith("callingPoint/lt8:crs")) {
            strcat(xStation->service[id].callingCrs,value);
            return;
        } else if (tagLevel == 11 && tagPath.endsWith("callingPoint/lt8:st") && addedStopLocation) {
            strlcpy(stcp,value,sizeof(stcp));
            // check there's still room to add the scheduled time of the calling point and calling times are enabled
            if (addCallingTimes && stcp[0] && (strlen(xStation->service[id].calling) + strlen(stcp) + 4) < sizeof(xStation->service[0].calling)) {
                sprintf(xStation->service[id].calling + strlen(xStation->service[id].calling)," \x9A%s\x9C",stcp);
            }
            return;
        } else if (tagLevel == 11 && tagPath.endsWith("callingPoint/lt8:et") && addedStopLocation) {
            if (isdigit(value[0])) {
                strlcpy(stcp,value,sizeof(stcp)); // Use the eta if available
                // remove previously saved schedule time
                if (addCallingTimes && catPos) xStation->service[id].calling[catPos] = '\0';
                // check there's still room to add the eta time of the calling point and calling times are enabled
                if (addCallingTimes && stcp[0] && (strlen(xStation->service[id].calling) + strlen(stcp) + 4) < sizeof(xStation->service[0].calling)) {
                    sprintf(xStation->service[id].calling + strlen(xStation->service[id].calling)," \x9B%s\x9C",stcp);
                }
            }
            return;
        } else if (tagLevel == 11 && tagPath.endsWith("callingPoint/lt8:isCancelled") && addedStopLocation) {
            if (strcmp(value,"true")==0) {
                // remove this calling point, it's cancelled
                *endCAL = '\0';
                endCAL = prevEndCAL;
                *endCALcrs = '\0';
                numStoppingPoints--;
            }
            addedStopLocation = false;
            return;
        } else if (tagLevel == 11 && tagName == "lt7:coachClass") {
            if (strcmp(value,"First")==0) {
                xStation->service[id].classesAvailable = xStation->service[id].classesAvailable | 1;
                if (coachID < MAXCOACHESPERSERVICE) xStation->service[id].coach[coachID].data = xStation->service[id].coach[coachID].data | 1;
            } else if (strcmp(value,"Standard")==0) {
                xStation->service[id].classesAvailable = xStation->service[id].classesAvailable | 2;
                if (coachID < MAXCOACHESPERSERVICE) xStation->service[id].coach[coachID].data = xStation->service[id].coach[coachID].data | 2;
            } else if (strcmp(value,"Mixed")==0) {
                xStation->service[id].classesAvailable = xStation->service[id].classesAvailable | 3;
                if (coachID < MAXCOACHESPERSERVICE) xStation->service[id].coach[coachID].data = xStation->service[id].coach[coachID].data | 3;
            }
            coaches++;
            return;
        } else if (tagLevel == 11 && tagName == "lt7:toilet") {
            if (coachID < MAXCOACHESPERSERVICE) {
                if (strcmp(value,"Accessible") == 0) xStation->service[id].coach[coachID].data = xStation->service[id].coach[coachID].data | 8;
                else if (strcmp(value,"Standard") == 0) xStation->service[id].coach[coachID].data = xStation->service[id].coach[coachID].data | 4;
            }
        } else if (tagLevel == 8 && tagName == "lt4:length") {
            xStation->service[id].trainLength = String(value).toInt();
            return;
        } else if (tagLevel == 8 && tagName == "lt4:operator") {
            strlcpy(xStation->service[id].opco,value,sizeof(xStation->service[0].opco));
            return;
        } else if (tagLevel == 8 && tagName == "lt4:operatorCode") {
            strlcpy(xStation->service[id].opcoId,value,sizeof(xStation->service[0].opcoId));
            return;
        } else if (tagLevel == 8 && tagName == "lt4:isCancelled") {
            if (strcmp(value,"true")==0) xStation->service[id].isCancelled = true;
            return;
        } else if (tagLevel == 8 && tagName == "lt4:serviceID") {
            strlcpy(xStation->service[id].serviceID,value,sizeof(xStation->service[0].serviceID));
            return;
        } else if (tagLevel == 10 && tagPath.startsWith("lt5:origin/lt4:location/lt4:loc")) {
            strlcpy(xStation->service[id].origin,value,sizeof(xStation->service[0].origin));
            return;
        } else if (tagLevel == 10 && tagPath.startsWith("lt5:origin/lt4:location/lt4:crs")) {
            strlcpy(xStation->service[id].originCrs,value,sizeof(xStation->service[0].originCrs));
            return;
        } else if (tagLevel == 8 && tagName == "lt4:serviceType") {
            if (strcmp(value,"train")==0) xStation->service[id].serviceType = TRAIN;
            else if (strcmp(value,"bus")==0) xStation->service[id].serviceType = BUS;
            return;
        } else if (tagLevel == 8 && tagName == "lt4:std") {
            // Starting a new service
            // If we're filtering on platform numbers, check if we need to keep the previous service (if there was one)
            if (filterPlatforms && !keepRoute && id>=0) {
                // We don't want this service, so clear it
                strcpy(xStation->service[id].sTime,"");
                strcpy(xStation->service[id].destination,"");
                strcpy(xStation->service[id].destinationCrs,"");
                strcpy(xStation->service[id].via,"");
                strcpy(xStation->service[id].viaCrs,"");
                strcpy(xStation->service[id].viaCrs2,"");
                strcpy(xStation->service[id].origin,"");
                strcpy(xStation->service[id].originCrs,"");
                strcpy(xStation->service[id].etd,"");
                strcpy(xStation->service[id].platform,"");
                strcpy(xStation->service[id].opco,"");
                strcpy(xStation->service[id].opcoId,"");
                strcpy(xStation->service[id].calling,"");
                strcpy(xStation->service[id].callingCrs,"");
                strcpy(xStation->service[id].serviceMessage,"");
                xStation->service[id].trainLength=0;
                xStation->service[id].classesAvailable=0;
                xStation->service[id].serviceType=0;
                xStation->service[id].isCancelled=false;
                xStation->service[id].isDelayed=false;
                for (int i=0;i<MAXCOACHESPERSERVICE;++i) {
                    strcpy(xStation->service[id].coach[i].number,"");
                    xStation->service[id].coach[i].data = 0;
                }
                xStation->numServices--;
                id--;
            } else {
                // If there are multiple stopping points, insert the "and" prior to the final destination
                if (numStoppingPoints>1 && endCAL != nullptr && id>=0 && strlen(xStation->service[id].calling) + 5 < sizeof(xStation->service[0].calling)) {
                    size_t tailLen = strlen(endCAL + 2) + 1;
                    memmove(endCAL + 5, endCAL + 2, tailLen);
                    memcpy(endCAL, " and ", 5);
                    endCAL = nullptr;
                } else if (numStoppingPoints==1 && strlen(xStation->service[id].calling) + 5 < sizeof(xStation->service[0].calling)) {
                    strcat(xStation->service[id].calling, " only");
                }
            }
            keepRoute = false;  // reset for next route
            endCAL = nullptr;
            endCALcrs = nullptr;
            stcp[0] = '\0';
            numStoppingPoints = 0;
            if (id>=0) {
                if (xStation->service[id].trainLength == 0) xStation->service[id].trainLength = coaches;
            }
            coaches=0;
            coachID=0;
            if (id < MAXBOARDSERVICES-1) {
                id++;
                xStation->numServices++;
            }
            strlcpy(xStation->service[id].sTime,value,sizeof(xStation->service[0].sTime));
            return;
        } else if (tagLevel == 8 && tagName == "lt4:etd") {
            strlcpy(xStation->service[id].etd,value,sizeof(xStation->service[0].etd));
            return;
        } else if (tagLevel == 10 && tagPath.startsWith("lt5:destination/lt4:location/lt4:lo")) {
            strlcpy(xStation->service[id].destination,value,sizeof(xStation->service[0].destination));
            return;
        } else if (tagLevel == 10 && tagPath.startsWith("lt5:destination/lt4:location/lt4:crs")) {
            strlcpy(xStation->service[id].destinationCrs,value,sizeof(xStation->service[0].destinationCrs));
            return;
        } else if (tagLevel == 10 && tagPath == "lt5:destination/lt4:location/lt4:via") {
            strlcpy(xStation->service[id].via,value,sizeof(xStation->service[0].via));
            return;
        } else if (tagLevel == 8 && tagName == "lt4:delayReason") {
            strlcpy(xStation->service[id].serviceMessage,value,sizeof(xStation->service[0].serviceMessage));
            xStation->service[id].isDelayed = true;
            return;
        } else if (tagLevel == 8 && tagName == "lt4:cancelReason") {
            strlcpy(xStation->service[id].serviceMessage,value,sizeof(xStation->service[0].serviceMessage));
            xStation->service[id].isCancelled = true;
            return;
        } else if (tagLevel == 8 && tagName == ("lt4:platform")) {
            strlcpy(xStation->service[id].platform,value,sizeof(xStation->service[0].platform));
            if (filterPlatforms && serviceMatchesFilter(platformFilter,xStation->service[id].platform)) keepRoute=true;
            return;
        } else if (tagLevel == 6 && tagName == "lt4:locationName") {
            strlcpy(xStation->location,value,sizeof(xStation->location));
            return;
        } else if (tagLevel == 6 && tagName == "lt4:platformAvailable") {
            if (strcmp(value,"true")==0) xStation->platformAvailable = true;
            return;
        } else if (tagPath.endsWith("nrccMessages/lt:message")) {    // tagLevel 7
            if (xMessages->numMessages < MAXBOARDMESSAGES) {
                xMessages->numMessages++;
                strlcpy(xMessages->messages[xMessages->numMessages-1],value,sizeof(xMessages->messages[0]));
            }
            return;
        }
    } else {
        // Loading service details
        if (tagLevel == 9 && greatGrandParentTagName.endsWith("previousCallingPoints")) {
            if (tagPath.endsWith("callingPoint/lt8:locationName")) {
                // Next location, save the previous one if it has an actual time
                if (thisLocation.actualTime[0]) {
                    strcpy(lastLocation.location,thisLocation.location);
                    strcpy(lastLocation.actualTime,thisLocation.actualTime);
                    strcpy(lastLocation.scheduledTime,thisLocation.scheduledTime);
                }
                strlcpy(thisLocation.location,value,MAXLOCATIONSIZE);
                thisLocation.actualTime[0]='\0';
                thisLocation.scheduledTime[0]='\0';
                return;
            } else if (tagPath.endsWith("callingPoint/lt8:st")) {
                strlcpy(thisLocation.scheduledTime,value,sizeof(thisLocation.scheduledTime));
                return;
            } else if (tagPath.endsWith("callingPoint/lt8:at")) {
                strlcpy(thisLocation.actualTime,value,sizeof(thisLocation.actualTime));
                return;
            }
        } else if (tagLevel ==6 && tagPath.endsWith("lt7:ata")) serviceArrived = true;
    }
}

void raildataXmlClient::attribute(const char *attr)
{
    if (loadingWDSL) {
        if (tagName == "soap:address") {
            String myURL = String(attr);
            if (myURL.startsWith("location=\"") && myURL.endsWith("\"")) {
                soapURL = myURL.substring(10,myURL.length()-1);
            }
        }
    } else if (fetchingDepartures && tagLevel==10 && tagName == "lt7:coach" && strncmp("number=",attr,7)==0 && coachID < MAXCOACHESPERSERVICE) {
        int p=0;
        for (int i=8;i<strlen(attr);++i) {
            if (attr[i]=='\"' || p==sizeof(xStation->service[0].coach[0].number)-1) break;
            xStation->service[id].coach[coachID].number[p++] = attr[i];
        }
        xStation->service[id].coach[coachID].number[p] = '\0';
    }
}
