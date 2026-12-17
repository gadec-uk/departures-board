/*
 * Departures Board / Matrix Departures Board / Departures Board +
 *
 * (c) 2025-2026 Gadec Software
 *
 * bustimes.org Client Library
 *
 * https://github.com/gadec-uk/
 *
 * This work is licensed under Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International.
 * To view a copy of this license, visit https://creativecommons.org/licenses/by-nc-sa/4.0/
 */

#include <busDataClient.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <cstring>

busDataClient::busDataClient(busTubeStation *station, sharedBufferSpace *sharedBuffer) : xBusStop(station), js(sharedBuffer) {}

//
// Strip HTML tags from string
//
String busDataClient::stripTag(String html) {
    String result = "";
    bool inTag = false;

    for (unsigned int i = 0; i < html.length(); i++) {
        char c = html.charAt(i);
        if (c == '<') {
            inTag = true;
        } else if (c == '>') {
            inTag = false;
        } else if (!inTag) {
            result += c;
        }
    }

    result.trim();
    return result;
}

// Custom comparator function to compare time strings
bool busDataClient::compareTimes(const busTubeService& a, const busTubeService& b) {
    // Convert time strings to integers for comparison
    int hour1, minute1, hour2, minute2;
    sscanf(a.sortTime, "%d:%d", &hour1, &minute1);
    sscanf(b.sortTime, "%d:%d", &hour2, &minute2);

    // Compare hours first
    if (hour1 != hour2) return hour1 < hour2;
    // If hours are equal, compare minutes
    return minute1 < minute2;
}

//
// Function to replace occurrences of a word or phrase in a character array
//
void busDataClient::replaceWord(char* input, const char* target, const char* replacement) {
    // Find the first occurrence of the target word
    char* pos = strstr(input, target);
    while (pos) {
        // Calculate the length of the target word
        size_t targetLen = strlen(target);
        // Calculate the length difference between target and replacement
        int diff = strlen(replacement) - targetLen;

        // Shift the remaining characters to accommodate the replacement
        memmove(pos + strlen(replacement), pos + targetLen, strlen(pos + targetLen) + 1);

        // Copy the replacement word into the position
        memcpy(pos, replacement, strlen(replacement));

        // Find the next occurrence of the target word
        pos = strstr(pos + strlen(replacement), target);
    }
}

// Trim leading and trailing spaces in-place
void busDataClient::trim(char* &start, char* &end) {
  while (start <= end && isspace(*start)) start++;
  while (end >= start && isspace(*end)) end--;
}

// Compare strings case-insensitively
bool busDataClient::equalsIgnoreCase(const char* a, int a_len, const char* b) {
  for (int i=0;i<a_len;i++) {
    if (tolower(a[i]) != tolower(b[i])) return false;
  }
  return b[a_len] == '\0';
}

// Check if the service is in the filter list (if there is one)
bool busDataClient::serviceMatchesFilter(const char* filter, const char* serviceId) {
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

void busDataClient::cleanFilter(const char* rawFilter, char* cleanedFilter, size_t maxLen) {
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

bool busDataClient::isDuplicateService(int serviceIndex) {
    for (int i=0;i<xBusStop->numServices;++i) {
        if (strcmp(xBusStop->service[serviceIndex].destinationName, xBusStop->service[i].destinationName) == 0
          && strcmp(xBusStop->service[serviceIndex].lineName, xBusStop->service[i].lineName) == 0
          && strcmp(xBusStop->service[serviceIndex].scheduled, xBusStop->service[i].scheduled) == 0
          && strcmp(xBusStop->service[serviceIndex].expected, xBusStop->service[i].expected) == 0) return true;
    }
    return false;
}

int busDataClient::fetchDeparturesPage(const char *locationId, const char *filter) {

    js->lastResultMessage[0] = '\0';

    WiFiClientSecure httpsClient;
    httpsClient.setInsecure();
    httpsClient.setTimeout(5000);
    httpsClient.setConnectionTimeout(5000);

    int retryCounter=0;
    while (!httpsClient.connect(apiHost,443) && (retryCounter++ < 10)){
        delay(200);
    }
    if (retryCounter>=10) {
        strcpy(js->lastResultMessage,"Error: Connect timed out");
        return UPD_NO_RESPONSE;
    }

    String request = "GET /stops/" + String(locationId) + "/departures" + String(pageOffset) + " HTTP/1.0\r\nHost: " + String(apiHost) + "\r\nConnection: close\r\n\r\n";
    httpsClient.print(request);
    retryCounter=0;
    while(!httpsClient.available() && retryCounter++ < 40) {
        delay(200);
    }

    if (!httpsClient.available()) {
        // no response within 8 seconds so exit
        httpsClient.stop();
        strcpy(js->lastResultMessage,"Error: GET timed out");
        return UPD_TIMEOUT;
    }

    // Parse status code
    String statusLine = httpsClient.readStringUntil('\n');
    if (!statusLine.startsWith("HTTP/") || statusLine.indexOf("200 OK") == -1) {
        httpsClient.stop();
        strlcpy(js->lastResultMessage,statusLine.c_str(),sizeof(js->lastResultMessage));
        if (statusLine.indexOf("401") > 0 || statusLine.indexOf("429") > 0) {
            return UPD_UNAUTHORISED;
        } else if (statusLine.indexOf("500") > 0) {
            return UPD_DATA_ERROR;
        } else {
            return UPD_HTTP_ERROR;
        }
    }

    // Skip the remaining headers
    while (httpsClient.connected() || httpsClient.available()) {
        String line = httpsClient.readStringUntil('\n');
        if (line == "\r") break;
        if (line.startsWith("Transfer-Encoding:") && line.indexOf("chunked") >= 0) bChunked=true;
    }

    // Start scraping the data
    unsigned long dataSendTimeout = millis() + 10000UL;
    int parseStep = PBT_START; // looking for the start of data
    int dataColumns = 0;
    bool serviceData;
    String serviceId;
    String destination;
    maxServicesRead = false;
    strcpy(pageOffset, "");

    while((httpsClient.available() || httpsClient.connected()) && (millis() < dataSendTimeout) && (!maxServicesRead)) {
        while(httpsClient.available() && !maxServicesRead) {
            String line = httpsClient.readStringUntil('\n');
            dataReceived+=line.length()+1;
            line.trim();
            if (line.length()) {
                if (line.indexOf("<p class=\"next\"")>=0) {
                    int hrefPos = line.indexOf("href=\"");
                    if (hrefPos > 0) {
                        int endPos = line.indexOf("\"",hrefPos+6);
                        if (endPos > 0 && (endPos-hrefPos-6) < sizeof(pageOffset)) {
                            strcpy(pageOffset, line.substring(hrefPos+6, endPos).c_str());
                            replaceWord(pageOffset,"&amp;","&");
                            replaceWord(pageOffset,"%3A",":");
                        }
                    }
                    maxServicesRead = true;
                } else if (line.indexOf("</body>")>=0) {
                    // end of page
                    maxServicesRead = true;
                } else {
                    switch (parseStep) {
                        case PBT_START:
                            if (line.indexOf("<tr>")>=0) parseStep = PBT_HEADER;
                            break;

                        case PBT_HEADER:
                            if (line.indexOf("</tr>")>=0) {
                                parseStep = PBT_SERVICE;
                                serviceData = false;
                            }
                            else if (line.substring(0,1)=="<") dataColumns++;
                            break;

                        case PBT_SERVICE:
                            if (line.indexOf("</table>")>=0) {
                                // Assume another day of data with headers
                                dataColumns=0;
                                parseStep = PBT_START;
                            }
                            else if (line.indexOf("</td>")>=0) parseStep = PBT_DESTINATION;
                            else if (line.substring(0,3)=="<td") serviceData = true;
                            else if (line.substring(0,7)=="<a href" && serviceData) {
                                // Get the service name from within the hyperlink
                                serviceId = stripTag(line);
                                strlcpy(xBusStop->service[id].lineName,serviceId.c_str(),MAXLINESIZE);
                            } else {
                                // must be a service Id without hyperlink
                                serviceId = line;
                                strlcpy(xBusStop->service[id].lineName,serviceId.c_str(),MAXLINESIZE);
                            }
                            break;

                        case PBT_DESTINATION:
                            if (line.indexOf("</td>")>=0) parseStep = PBT_SCHEDULED;
                            else if (line.substring(0,1)!="<") {
                                strlcpy(xBusStop->service[id].destinationName,line.c_str(),MAXLOCATIONSIZE);
                            } else if (line.indexOf("class=\"vehicle\"")>=0) {
                                // Get the vehicle details
                                String vehicle = stripTag(line);
                                // Strip off ticket m/c if it's included
                                int tikregsep = vehicle.indexOf(" - ");
                                if (tikregsep>0) {
                                    vehicle = vehicle.substring(tikregsep+3);
                                    vehicle.trim();
                                }
                                if ((strlen(xBusStop->service[id].destinationName) + vehicle.length() + 3) < sizeof(xBusStop->service[id].destinationName)) {
                                    sprintf(xBusStop->service[id].destinationName,"%s (%s)",xBusStop->service[id].destinationName,vehicle.c_str());
                                }
                            }
                            break;

                        case PBT_SCHEDULED:
                            if (line.indexOf("</td>")>=0) {
                                if (dataColumns == 4) parseStep = PBT_EXPECTED; else {
                                    strcpy(xBusStop->service[id].expected,"");
                                    parseStep = PBT_HEADER;
                                    if (serviceMatchesFilter(filter,xBusStop->service[id].lineName) && !isDuplicateService(id)) id++;
                                    if (id>=MAXBOARDSERVICES) maxServicesRead=true;
                                }
                            } else if (line.substring(0,1)!="<") {
                                strlcpy(xBusStop->service[id].scheduled,line.c_str(),sizeof(xBusStop->service[id].scheduled));
                            }
                            break;

                        case PBT_EXPECTED:
                            if (line.indexOf("</td>")>=0) {
                                parseStep = PBT_HEADER;
                                if (serviceMatchesFilter(filter,xBusStop->service[id].lineName) && !isDuplicateService(id)) id++;
                                if (id>=MAXBOARDSERVICES) maxServicesRead=true;
                            }
                            else if (line.substring(0,1)!="<") {
                                strlcpy(xBusStop->service[id].expected,line.c_str(),sizeof(xBusStop->service[id].expected));
                            }
                            break;
                    }
                }
            }
        }
        delay(5);
    }

    httpsClient.stop();
    if (millis() >= dataSendTimeout) {
        sprintf(js->lastResultMessage,"Error: Timeout after %d bytes",dataReceived);
        return UPD_TIMEOUT;
    }

    xBusStop->numServices = id;
    return UPD_SUCCESS;

}

int busDataClient::fetchDepartures(rdStation *station, const char *locationId, const char *filter) {

    unsigned long perfTimer=millis();
    strcpy(pageOffset, "");
    dataReceived = 0;
    bChunked = false;
    id=0;
    int pagesLoaded = 0;
    boardChanged=false;

    xBusStop->numServices = 0;
    for (int i=0;i<MAXBOARDSERVICES;i++) {
        strcpy(xBusStop->service[i].destinationName,"Check front of bus");
        strcpy(xBusStop->service[i].scheduled,"");
        strcpy(xBusStop->service[i].expected,"");
    }

    js->lastResultMessage[0] = '\0';

    do {
        int fetchPageResult = fetchDeparturesPage(locationId,filter);
        if (fetchPageResult != UPD_SUCCESS) {
            return fetchPageResult; // return immediately if failure
        }
        pagesLoaded++;
    } while (xBusStop->numServices < MAXBOARDSERVICES && strlen(pageOffset) && pagesLoaded < MAX_SCANNED_PAGES);

    getLocalTime(&timeinfo);
    int hour, minute;
    // Remove &amp; from destination name, set sort time
    for (int i=0;i<xBusStop->numServices;i++) {
        replaceWord(xBusStop->service[i].destinationName,"&amp;","&");
        if (isDigit(xBusStop->service[i].expected[0])) {
            strcpy(xBusStop->service[i].sortTime,xBusStop->service[i].expected);
        } else {
            strcpy(xBusStop->service[i].sortTime,xBusStop->service[i].scheduled);
        }
        // Determine if the time has rolled over to tomorrow for the sort to work correctly.
        sscanf(xBusStop->service[i].sortTime, "%d:%d", &hour, &minute);
        if (hour < (timeinfo.tm_hour - 1)) sprintf(xBusStop->service[i].sortTime,"%02d:%02d",hour+24,minute);
    }

    // Sort the services by actual departure time
    size_t arraySize = xBusStop->numServices;
    std::sort(xBusStop->service, xBusStop->service+arraySize,compareTimes);

    // Check if any of the services have changed
    if (xBusStop->numServices != station->numServices) boardChanged=true;
    else if (xBusStop->numServices && strcmp(xBusStop->service[0].destinationName,station->service[0].destination) || strcmp(xBusStop->service[0].lineName,station->service[0].via)) boardChanged=true;

    UBaseType_t uxHighWaterMark = uxTaskGetStackHighWaterMark(NULL);
    if (boardChanged) {
        sprintf(js->lastResultMessage+strlen(js->lastResultMessage),"OK: UP D:%d P:%d T:%d S:%d %s",dataReceived,pagesLoaded,millis()-perfTimer,uxHighWaterMark,bChunked?"C!":"");
        return UPD_SUCCESS;
    } else {
        sprintf(js->lastResultMessage+strlen(js->lastResultMessage),"OK: NC D:%d P:%d T:%d S:%d %s",dataReceived,pagesLoaded,millis()-perfTimer,uxHighWaterMark,bChunked?"C!":"");
        return UPD_NO_CHANGE;
    }
}

void busDataClient::loadDepartures(rdStation *station) {
    // Update the callers data with the new data
    station->boardChanged = boardChanged;
    station->numServices = xBusStop->numServices;
    for (int i=0;i<xBusStop->numServices;i++) {
        strcpy(station->service[i].destination,xBusStop->service[i].destinationName);
        strcpy(station->service[i].via,xBusStop->service[i].lineName);
        strcpy(station->service[i].sTime,xBusStop->service[i].scheduled);
        strcpy(station->service[i].etd,xBusStop->service[i].expected);
    }
}