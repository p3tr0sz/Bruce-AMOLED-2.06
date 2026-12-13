#include <array>
#include <sdkconfig.h> // CONFIG_IDF_TARGET_ESP32P4 lives here; must precede the P4 guard below
#ifndef __ESP_CONNECTION_H__
#define __ESP_CONNECTION_H__
#if !defined(LITE_VERSION)
#include <esp_now.h>
#include <globals.h>
#include <vector>

#define ESP_FILENAME_SIZE 30
#define ESP_FILEPATH_SIZE 50
#define ESP_DATA_SIZE 150
#define ESP_MAX_PEERS 32

class EspConnection {
public:
    enum Status {
        CONNECTING,
        STARTED,
        WAITING,
        FAILED,
        SUCCESS,
        ABORTED,
    };

    // Struct has to be 250 B max
    struct Message {
        char filename[ESP_FILENAME_SIZE] = {};
        char filepath[ESP_FILEPATH_SIZE] = {};
        char data[ESP_DATA_SIZE] = {};
        size_t dataSize = 0;
        size_t totalBytes = 0;
        size_t bytesSent = 0;
        bool isFile = false;
        bool done = false;
        bool ping = false;
        bool pong = false;

        // Constructor to initialize defaults
        Message()
            : filename{}, filepath{}, data{}, dataSize(0), totalBytes(0), bytesSent(0), isFile(false),
              done(false), ping(false), pong(false) {}
    };

    EspConnection();
    ~EspConnection();

    static void setInstance(EspConnection *conn) { instance = conn; }

    static void onDataSentStatic(const wifi_tx_info_t *info, esp_now_send_status_t status);
    static void onDataRecvStatic(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len);

protected:
    volatile Status recvStatus = WAITING;
    volatile Status sendStatus = WAITING;
    uint8_t dstAddress[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    uint8_t lastSenderMac[6] = {0};
    uint8_t broadcastAddress[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    bool hasAuthorizedPeer = false;
    std::vector<Message> recvQueue;
    std::vector<std::array<uint8_t, 6>> recvSenders; // sender MAC of each queued frame (parallel to recvQueue)
    // Pong senders seen by the callback; the main task turns them into menu options
    uint8_t pendingPeers[ESP_MAX_PEERS][6] = {};
    uint8_t pendingPeerCount = 0;
    portMUX_TYPE recvMux = portMUX_INITIALIZER_UNLOCKED;
    // Thread-safe access to recvQueue (producer: ESP-NOW callback, consumer: main loop)
    bool popRecv(Message &out, uint8_t *senderMac = nullptr) {
        bool ok = false;
        portENTER_CRITICAL(&recvMux);
        if (!recvQueue.empty()) {
            out = recvQueue.front();
            recvQueue.erase(recvQueue.begin());
            if (senderMac && !recvSenders.empty()) memcpy(senderMac, recvSenders.front().data(), 6);
            if (!recvSenders.empty()) recvSenders.erase(recvSenders.begin());
            ok = true;
        }
        portEXIT_CRITICAL(&recvMux);
        return ok;
    }
    void clearRecv() {
        portENTER_CRITICAL(&recvMux);
        recvQueue.clear();
        recvSenders.clear();
        portEXIT_CRITICAL(&recvMux);
    }

    // Pairing code -> ESP-NOW PMK/LMK. Unicast frames to/from a paired peer are CCMP-encrypted by the
    // radio, so a device without the code cannot inject or read them. Empty code = legacy open mode.
    bool pairingEnabled = false;
    uint8_t pairLmk[16] = {};
    void configurePairing();

    bool beginSend();
    bool beginEspnow();

    Message createMessage(String text);
    Message createFileMessage(File file);
    Message createPingMessage();
    Message createPongMessage();

    void sendPing();
    void sendPong(const uint8_t *mac);

    bool setupPeer(const uint8_t *mac);
    void appendPeerToList(const uint8_t *mac);
    void setDstAddress(const uint8_t *address) {
        memcpy(dstAddress, address, 6);
        hasAuthorizedPeer = (memcmp(dstAddress, broadcastAddress, 6) != 0);
    }
    bool isAuthorizedPeer(const uint8_t *mac) const {
        return hasAuthorizedPeer && mac && (memcmp(dstAddress, mac, 6) == 0);
    }

    String macToString(const uint8_t *mac);
    void printMessage(Message message);

    void onDataSent(const uint8_t *mac_addr, esp_now_send_status_t status);
    void onDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len);

private:
    static EspConnection *instance;
};

#endif
#endif
