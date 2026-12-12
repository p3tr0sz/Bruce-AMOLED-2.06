#pragma once
#include <Arduino.h>
#include <Wire.h>
#define PN532_MIFARE_ISO14443A 0x00
#define PN532_I2C_ADDRESS 0x24
#define PN532_PREAMBLE 0x00
#define PN532_STARTCODE1 0x00
#define PN532_STARTCODE2 0xFF
#define PN532_POSTAMBLE 0x00
#define PN532_HOSTTOPN532 0xD4
#define PN532_PN532TOHOST 0xD5
#define PN532_COMMAND_GETFIRMWAREVERSION 0x02
#define PN532_COMMAND_SAMCONFIGURATION 0x14
#define PN532_COMMAND_RFCONFIGURATION 0x32
#define PN532_COMMAND_INLISTPASSIVETARGET 0x4A
#define PN532_COMMAND_INDATAEXCHANGE 0x40
#define PN532_COMMAND_INCOMMUNICATETHRU 0x42
#define PN532_I2C_READY 0x01
class Adafruit_PN532 {
public:
    template <typename... A> Adafruit_PN532(A...) {}
    template <typename... A> bool begin(A...) { return false; }
    uint32_t getFirmwareVersion() { return 0; }
    bool SAMConfig() { return false; }
    template <typename... A> bool readPassiveTargetID(A...) { return false; }
    template <typename... A> bool inDataExchange(A...) { return false; }
    template <typename... A> uint8_t mifareclassic_AuthenticateBlock(A...) { return 0; }
    template <typename... A> uint8_t mifareclassic_ReadDataBlock(A...) { return 0; }
    template <typename... A> uint8_t mifareclassic_WriteDataBlock(A...) { return 0; }
    template <typename... A> uint8_t mifareultralight_ReadPage(A...) { return 0; }
    template <typename... A> uint8_t mifareultralight_WritePage(A...) { return 0; }
    template <typename... A> bool setPassiveActivationRetries(A...) { return false; }
};
