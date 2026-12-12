#pragma once
#include <Arduino.h>
namespace PN532KillerCmd {
enum class WorkMode { Reader, Emulator, Sniffer };
enum class TagType { MFC1K, NTAG, ISO15693, EM4100 };
enum class ReaderProtocol { HF_ISO14443A, HF_ISO15693, LF_EM4100 };
enum class SnifferType { MFKey32v2, MFKey64, Darkside };
} // namespace PN532KillerCmd
class PN532Killer {
public:
    template <typename... A> PN532Killer(A...) {}
    int tagIndex = 0;
};
