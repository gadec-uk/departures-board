/*
 * Departures Board (c) 2025-2026 Gadec Software
 *
 * DFPlayer Library - minimal library for control of DFPlayer Mini boards
 *
 * https://github.com/gadec-uk/departures-board
 *
 * This work is licensed under Creative Commons Attribution-NonCommercial-ShareAlike 4.0 International.
 * To view a copy of this license, visit https://creativecommons.org/licenses/by-nc-sa/4.0/
 */

 #include "DFPlayer.h"

DFPlayer::DFPlayer(Stream &stream, uint8_t busyPin) {
  _serial = &stream;
  _busyPin = busyPin;
  pinMode(_busyPin,INPUT);
}

void DFPlayer::clearResponse(unsigned long timeout) {
    unsigned long start = millis();
    // flush serial input
    while (_serial->available() && millis()-start < timeout) _serial->read();
    // Clear the response frame
    for (int i=0;i<DFP_FRAME_SIZE;++i) respFrame[i] = 0;
}

void DFPlayer::sendFrame(uint8_t command, uint8_t paramMSB, uint8_t paramLSB) {
    cmdFrame[3] = command;
    cmdFrame[5] = paramMSB;
    cmdFrame[6] = paramLSB;

    // Calculate checksum
    uint16_t checksum = 0;
    for (int i=1;i<7;++i) checksum += cmdFrame[i];
    checksum = -checksum;
    cmdFrame[7] = (uint8_t)(checksum>>8);
    cmdFrame[8] = (uint8_t)(checksum);

    _serial->write(cmdFrame,DFP_FRAME_SIZE);
    vTaskDelay(pdMS_TO_TICKS(10));
}

bool DFPlayer::isPlaying() {
    return (digitalRead(_busyPin) == LOW);
}

int DFPlayer::reset(bool getStatus, unsigned long timeout) {

    if (getStatus) {
        unsigned long start = millis();
        clearResponse(timeout);
        sendFrame(0x0C,0x00,0x00);
        bool startFound = false;
        int fPos = 1;
        while (millis()-start < timeout) {
            if (!startFound && _serial->available()) {
                respFrame[0] = _serial->read();
                if (respFrame[0] == 0x7E) startFound = true;
            } else if (startFound && _serial->available()) {
                respFrame[fPos++] = _serial->read();
                if (fPos == DFP_FRAME_SIZE) break;
            } else {
                delay(10);
            }
        }

        if (millis()-start < timeout) {
            responseTimeMs = millis()-start;
            log_i("Reset response in %d ms",millis()-start);
            // Check for a valid response
            if (respFrame[0] == 0x7E && respFrame[3] == 0x3F) {
                log_i("DFPlayer reset result: %X",(respFrame[5] << 8) | respFrame[6]);
                return (respFrame[5] << 8) | respFrame[6];
            } else {
                log_w("Unexpected response from DFPlayer reset [%X] %d",respFrame[3],(respFrame[5] << 8) | respFrame[6]);
                return -respFrame[3];  // unexpected response
            }
        }

        return -2;  // timeout

    } else {
        sendFrame(0x0C,0x00,0x00);
        vTaskDelay(pdMS_TO_TICKS(500));
        return 0;
    }
}

void DFPlayer::setVolume(uint8_t volume) {
    if (volume <= 30) {
        sendFrame(DFP_CMD_SET_VOLUME,0x00,volume);
    }
}

void DFPlayer::setEQ(uint8_t eq) {
    if (eq <= 5) {
        sendFrame(DFP_CMD_SET_EQ,0x00,eq);
    }
}

void DFPlayer::sleep() {
    sendFrame(DFP_CMD_SLEEP,0x00,0x00);
}

void DFPlayer::playFolderFile(uint8_t folder, uint8_t file) {
    if (folder && folder < 100 && file) sendFrame(0x0F,folder,file);
}

void DFPlayer::playFile(uint16_t file) {
    if (file && file<3000) {
        sendFrame(0x12,(uint8_t)(file>>8),(uint8_t)(file));
    }
}

 int DFPlayer::query(uint8_t cmd, uint8_t DH, uint8_t DL, unsigned long timeout) {

    unsigned long start = millis();

    clearResponse(timeout);

    sendFrame(cmd,DH,DL);

    while (_serial->available() < 10 && millis()-start < timeout) delay(20);
    if (_serial->available()>=10) {
        for (int i=0;i<DFP_FRAME_SIZE;++i) respFrame[i] = _serial->read();
        // Check for a valid response
        responseTimeMs = millis()-start;
        if (respFrame[0] == 0x7E && respFrame[3] == cmd) {
            return (respFrame[5] << 8) | respFrame[6];
        } else {
            log_w("Unexpected response from DFPlayer cmd %X [%X] %d",cmd,respFrame[3],(respFrame[5] << 8) | respFrame[6]);
            return -respFrame[3];  // unexpected response
        }
    }

    return -2;  // timeout
}

uint16_t DFPlayer::getLastResult() {
    return (respFrame[5] << 8) | respFrame[6];
}