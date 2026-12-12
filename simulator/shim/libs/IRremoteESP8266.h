// IRremoteESP8266 types. The board has no IR LED or receiver.
#pragma once
#include <Arduino.h>
enum decode_type_t { UNKNOWN = -1, UNUSED = 0, RC5, RC6, NEC, SONY, PANASONIC, JVC, SAMSUNG, WHYNTER, AIWA_RC_T501, LG, SANYO, MITSUBISHI, DISH, SHARP, COOLIX, DAIKIN, DENON, KELVINATOR, SHERWOOD, MITSUBISHI_AC, RCMM, SANYO_LC7461, RC5X, GREE, PRONTO, NEC_LIKE, ARGO, TROTEC, NIKAI, RAW, GLOBALCACHE, kLastDecodeType = 255 };
#define kNECBits 32
#define kSonyMinBits 12
#define kSamsungBits 32
#define kRC5Bits 13
#define kRC6Mode0Bits 20
#define kPanasonicBits 48
#define kNoRepeat 0
#define kRawTick 2
#define kTimeoutMs 15
#define kStateSizeMax 53
