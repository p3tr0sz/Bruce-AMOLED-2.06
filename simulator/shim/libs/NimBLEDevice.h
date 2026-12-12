// NimBLE-Arduino types referenced by firmware headers. There is no Bluetooth
// controller in the simulator: nothing here advertises, scans or connects.
#pragma once
#include <Arduino.h>
#include <string>
#include <vector>

class NimBLEServer;
class NimBLEClient;
class NimBLECharacteristic;
class NimBLEAdvertisedDevice;
class NimBLEScanResults;

class NimBLEUUID {
public:
    NimBLEUUID() {}
    NimBLEUUID(const char *) {}
    NimBLEUUID(const std::string &) {}
    NimBLEUUID(uint16_t) {}
    NimBLEUUID(uint32_t) {}
    std::string toString() const { return ""; }
    bool equals(const NimBLEUUID &) const { return false; }
    bool operator==(const NimBLEUUID &) const { return false; }
};
class NimBLEAddress {
public:
    NimBLEAddress() {}
    NimBLEAddress(const std::string &, uint8_t type = 0) {}
    NimBLEAddress(const char *, uint8_t type = 0) {}
    NimBLEAddress(const uint8_t *, uint8_t type = 0) {}
    std::string toString() const { return "00:00:00:00:00:00"; }
    uint8_t getType() const { return 0; }
    const uint8_t *getVal() const { static uint8_t v[6]; return v; }
    bool operator==(const NimBLEAddress &) const { return true; }
    bool operator!=(const NimBLEAddress &) const { return false; }
};
class NimBLEConnInfo {
public:
    NimBLEAddress getAddress() const { return NimBLEAddress(); }
    NimBLEAddress getIdAddress() const { return NimBLEAddress(); }
    uint16_t getConnHandle() const { return 0; }
    uint16_t getMTU() const { return 23; }
    bool isEncrypted() const { return false; }
    bool isAuthenticated() const { return false; }
    bool isBonded() const { return false; }
};
class NimBLEAttValue {
public:
    const uint8_t *data() const { return nullptr; }
    size_t length() const { return 0; }
    size_t size() const { return 0; }
    const char *c_str() const { return ""; }
    operator std::string() const { return ""; }
};
class NimBLEDescriptor {
public:
    template <typename... A> void setValue(A...) {}
};
class NimBLECharacteristicCallbacks {
public:
    virtual ~NimBLECharacteristicCallbacks() {}
    virtual void onRead(NimBLECharacteristic *, NimBLEConnInfo &) {}
    virtual void onWrite(NimBLECharacteristic *, NimBLEConnInfo &) {}
    virtual void onStatus(NimBLECharacteristic *, int) {}
    virtual void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t) {}
};
class NimBLECharacteristic {
public:
    template <typename... A> void setValue(A...) {}
    NimBLEAttValue getValue() { return NimBLEAttValue(); }
    template <typename... A> bool notify(A...) { return false; }
    template <typename... A> bool indicate(A...) { return false; }
    void setCallbacks(NimBLECharacteristicCallbacks *) {}
    NimBLEUUID getUUID() const { return NimBLEUUID(); }
    template <typename... A> NimBLEDescriptor *createDescriptor(A...) { return nullptr; }
};
namespace NIMBLE_PROPERTY {
enum { READ = 1, READ_ENC = 2, READ_AUTHEN = 4, READ_AUTHOR = 8, WRITE = 16, WRITE_NR = 32, WRITE_ENC = 64,
       WRITE_AUTHEN = 128, WRITE_AUTHOR = 256, BROADCAST = 512, NOTIFY = 1024, INDICATE = 2048 };
}
class NimBLEService {
public:
    template <typename... A> NimBLECharacteristic *createCharacteristic(A...) { return nullptr; }
    NimBLECharacteristic *getCharacteristic(const NimBLEUUID &) { return nullptr; }
    bool start() { return false; }
    NimBLEUUID getUUID() const { return NimBLEUUID(); }
};
class NimBLEServerCallbacks {
public:
    virtual ~NimBLEServerCallbacks() {}
    virtual void onConnect(NimBLEServer *, NimBLEConnInfo &) {}
    virtual void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int) {}
    virtual void onMTUChange(uint16_t, NimBLEConnInfo &) {}
    virtual uint32_t onPassKeyDisplay() { return 0; }
    virtual void onConfirmPassKey(NimBLEConnInfo &, uint32_t) {}
    virtual void onAuthenticationComplete(NimBLEConnInfo &) {}
    virtual void onIdentity(NimBLEConnInfo &) {}
};
class NimBLEAdvertisementData {
public:
    template <typename... A> bool addData(A...) { return true; }
    template <typename... A> bool setFlags(A...) { return true; }
    template <typename... A> bool setName(A...) { return true; }
    template <typename... A> bool setManufacturerData(A...) { return true; }
    template <typename... A> bool setCompleteServices(A...) { return true; }
    template <typename... A> bool setAppearance(A...) { return true; }
};
class NimBLEAdvertising {
public:
    template <typename... A> bool start(A...) { return false; }
    bool stop() { return true; }
    bool isAdvertising() { return false; }
    template <typename... A> bool setAdvertisementData(A...) { return true; }
    template <typename... A> bool setScanResponseData(A...) { return true; }
    template <typename... A> bool addServiceUUID(A...) { return true; }
    template <typename... A> void setAppearance(A...) {}
    template <typename... A> void setMinInterval(A...) {}
    template <typename... A> void setMaxInterval(A...) {}
    template <typename... A> void enableScanResponse(A...) {}
    template <typename... A> bool setName(A...) { return true; }
};
class NimBLEServer {
public:
    template <typename... A> NimBLEService *createService(A...) { return nullptr; }
    NimBLEService *getServiceByUUID(const NimBLEUUID &) { return nullptr; }
    void setCallbacks(NimBLEServerCallbacks *, bool deleteCallbacks = true) {}
    NimBLEAdvertising *getAdvertising() { return nullptr; }
    template <typename... A> bool startAdvertising(A...) { return false; }
    bool stopAdvertising() { return true; }
    int getConnectedCount() { return 0; }
    template <typename... A> bool disconnect(A...) { return true; }
    void advertiseOnDisconnect(bool) {}
    template <typename... A> void updateConnParams(A...) {}
    void start() {}
};
class NimBLEAdvertisedDevice {
public:
    NimBLEAddress getAddress() const { return NimBLEAddress(); }
    std::string getName() const { return ""; }
    int getRSSI() const { return 0; }
    bool haveName() const { return false; }
    bool haveManufacturerData() const { return false; }
    std::string getManufacturerData(uint8_t i = 0) const { return ""; }
    bool haveServiceUUID() const { return false; }
    NimBLEUUID getServiceUUID(uint8_t i = 0) const { return NimBLEUUID(); }
    bool isAdvertisingService(const NimBLEUUID &) const { return false; }
    const std::vector<uint8_t> &getPayload() const { static std::vector<uint8_t> p; return p; }
    std::string toString() const { return ""; }
    uint8_t getAddressType() const { return 0; }
};
class NimBLEScanResults {
public:
    int getCount() const { return 0; }
    const NimBLEAdvertisedDevice *getDevice(uint32_t) const { return nullptr; }
};
class NimBLEScanCallbacks {
public:
    virtual ~NimBLEScanCallbacks() {}
    virtual void onDiscovered(const NimBLEAdvertisedDevice *) {}
    virtual void onResult(const NimBLEAdvertisedDevice *) {}
    virtual void onScanEnd(const NimBLEScanResults &, int) {}
};
class NimBLEScan {
public:
    template <typename... A> void setScanCallbacks(A...) {}
    void setActiveScan(bool) {}
    void setInterval(uint16_t) {}
    void setWindow(uint16_t) {}
    void setMaxResults(uint8_t) {}
    void setDuplicateFilter(uint8_t) {}
    template <typename... A> bool start(A...) { return false; }
    bool stop() { return true; }
    bool isScanning() { return false; }
    void clearResults() {}
    NimBLEScanResults getResults() { return NimBLEScanResults(); }
    template <typename... A> NimBLEScanResults getResults(A...) { return NimBLEScanResults(); }
};
class NimBLERemoteDescriptor {};
class NimBLERemoteCharacteristic {
public:
    NimBLEAttValue readValue() { return NimBLEAttValue(); }
    template <typename... A> bool writeValue(A...) { return false; }
    template <typename... A> bool subscribe(A...) { return false; }
    bool canRead() { return false; }
    bool canWrite() { return false; }
    bool canWriteNoResponse() { return false; }
    bool canNotify() { return false; }
    bool canIndicate() { return false; }
    NimBLEUUID getUUID() const { return NimBLEUUID(); }
    uint16_t getHandle() const { return 0; }
};
class NimBLERemoteService {
public:
    NimBLERemoteCharacteristic *getCharacteristic(const NimBLEUUID &) { return nullptr; }
    const std::vector<NimBLERemoteCharacteristic *> &getCharacteristics(bool refresh = false) {
        static std::vector<NimBLERemoteCharacteristic *> v;
        return v;
    }
    NimBLEUUID getUUID() const { return NimBLEUUID(); }
};
class NimBLEClientCallbacks {
public:
    virtual ~NimBLEClientCallbacks() {}
    virtual void onConnect(NimBLEClient *) {}
    virtual void onConnectFail(NimBLEClient *, int) {}
    virtual void onDisconnect(NimBLEClient *, int) {}
    virtual bool onConnParamsUpdateRequest(NimBLEClient *, const void *) { return true; }
    virtual void onPassKeyEntry(NimBLEConnInfo &) {}
    virtual void onAuthenticationComplete(NimBLEConnInfo &) {}
    virtual void onConfirmPasskey(NimBLEConnInfo &, uint32_t) {}
};
class NimBLEClient {
public:
    template <typename... A> bool connect(A...) { return false; }
    template <typename... A> bool disconnect(A...) { return true; }
    bool isConnected() const { return false; }
    void setClientCallbacks(NimBLEClientCallbacks *, bool del = true) {}
    template <typename... A> void setConnectionParams(A...) {}
    void setConnectTimeout(uint32_t) {}
    NimBLERemoteService *getService(const NimBLEUUID &) { return nullptr; }
    const std::vector<NimBLERemoteService *> &getServices(bool refresh = false) {
        static std::vector<NimBLERemoteService *> v;
        return v;
    }
    bool discoverAttributes() { return false; }
    bool secureConnection() { return false; }
    NimBLEAddress getPeerAddress() const { return NimBLEAddress(); }
    int getRssi() { return 0; }
    uint16_t getMTU() const { return 23; }
    NimBLEConnInfo getConnInfo() const { return NimBLEConnInfo(); }
    int getLastError() const { return 0; }
};
#define HID_KEYBOARD 0x03C1
#define HID_MOUSE 0x03C2
#define HID_GAMEPAD 0x03C4
class NimBLEHIDDevice {
public:
    NimBLEHIDDevice(NimBLEServer *) {}
};
class NimBLEBeacon {
public:
    struct BeaconData {};
    template <typename... A> void setData(A...) {}
    template <typename... A> void setManufacturerId(A...) {}
    template <typename... A> void setMajor(A...) {}
    template <typename... A> void setMinor(A...) {}
    template <typename... A> void setProximityUUID(A...) {}
    template <typename... A> void setSignalPower(A...) {}
};
#define BLE_GAP_LE_PHY_1M_MASK 0x01
#define BLE_GAP_LE_PHY_2M_MASK 0x02

class NimBLEDevice {
public:
    static bool setDefaultPhy(uint8_t, uint8_t) { return true; }
    static bool init(const std::string &) { return false; }
    static bool deinit(bool clearAll = false) { return true; }
    static bool isInitialized() { return false; }
    static NimBLEServer *createServer() { return nullptr; }
    static NimBLEServer *getServer() { return nullptr; }
    static NimBLEClient *createClient() { return nullptr; }
    template <typename... A> static NimBLEClient *createClient(A...) { return nullptr; }
    static bool deleteClient(NimBLEClient *) { return true; }
    static NimBLEScan *getScan() { static NimBLEScan s; return &s; }
    static NimBLEAdvertising *getAdvertising() { static NimBLEAdvertising a; return &a; }
    static NimBLEAddress getAddress() { return NimBLEAddress(); }
    template <typename... A> static bool setPower(A...) { return true; }
    template <typename... A> static void setSecurityAuth(A...) {}
    template <typename... A> static void setSecurityIOCap(A...) {}
    template <typename... A> static void setSecurityPasskey(A...) {}
    template <typename... A> static bool setMTU(A...) { return true; }
    template <typename... A> static bool setOwnAddrType(A...) { return true; }
    template <typename... A> static bool setOwnAddr(A...) { return true; }
    template <typename... A> static bool setDeviceName(A...) { return true; }
    static std::string toString() { return ""; }
};
typedef NimBLEScan BLEScan;
typedef NimBLEServer BLEServer;
typedef NimBLEDevice BLEDevice;
typedef NimBLEAdvertising BLEAdvertising;
typedef NimBLECharacteristic BLECharacteristic;
typedef NimBLEUUID BLEUUID;
typedef NimBLEAddress BLEAddress;
typedef NimBLEAdvertisedDevice BLEAdvertisedDevice;
typedef NimBLEAdvertisementData BLEAdvertisementData;
typedef NimBLEBeacon BLEBeacon;
typedef NimBLEClient BLEClient;
typedef NimBLERemoteService BLERemoteService;
typedef NimBLERemoteCharacteristic BLERemoteCharacteristic;
typedef NimBLEService BLEService;
#define ESP_PWR_LVL_P9 9
#define ESP_PWR_LVL_P20 20
#define ESP_PWR_LVL_P21 21
#define BLE_HS_IO_NO_INPUT_OUTPUT 3
#define BLE_HS_ADV_F_DISC_GEN 2
#define BLE_HS_ADV_F_BREDR_UNSUP 4
#define BLE_OWN_ADDR_PUBLIC 0
#define BLE_OWN_ADDR_RANDOM 1
#define BLE_ADDR_PUBLIC 0
#define BLE_ADDR_RANDOM 1
