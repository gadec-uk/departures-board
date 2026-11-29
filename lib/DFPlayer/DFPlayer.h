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

#pragma once
#include <Arduino.h>

#define DFP_FRAME_SIZE  10
#define DFP_CMD_SET_VOLUME 0x06
#define DFP_CMD_SET_EQ 0x07
#define DFP_CMD_SLEEP 0x0A
#define DFP_CMD_ONLINE_DEVICES 0x3F
#define DFP_CMD_ERROR 0x40
#define DFP_CMD_CURRENT_VOLUME 0x43
#define DFP_CMD_FIRMWARE 0x46
#define DFP_CMD_TOTAL_TRACKS_SD 0x48
#define DFP_CMD_TOTAL_TRACKS_IN_FOLDER 0x4E
#define DFP_CMD_TOTAL_FOLDERS 0x4F

class DFPlayer {

  private:
    Stream* _serial;
    uint8_t _busyPin;
    uint8_t cmdFrame[DFP_FRAME_SIZE] = {0x7E, 0xFF, 06, 00, 00, 00, 00, 00, 00, 0xEF};
    void clearResponse(unsigned long timeout);
    void sendFrame(uint8_t command, uint8_t paramMSB, uint8_t paramLSB);

  public:
    DFPlayer(Stream &stream, uint8_t busyPin);
    bool isPlaying();
    int reset(bool getStatus = false, unsigned long timeout = 3000);
    void setVolume(uint8_t volume);
    void setEQ(uint8_t eq);
    void sleep();
    void playFolderFile(uint8_t folder, uint8_t file);
    void playFile(uint16_t file);
    int query(uint8_t cmd, uint8_t DH = 0, uint8_t DL = 0, unsigned long timeout = 1500);
    uint16_t getLastResult();
    uint8_t respFrame[DFP_FRAME_SIZE];
    unsigned long responseTimeMs;
};
