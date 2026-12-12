// Wi-Fi station/AP API. The simulated board has no radio: it never connects
// and scans find nothing.
#pragma once
#include <Arduino.h>
#include "WiFiClient.h"
#include "WiFiServer.h"
#include "WiFiType.h"
#include "WiFiUdp.h"
#include "esp_wifi.h"
#include "esp_netif.h"
typedef size_t network_event_handle_t;
typedef size_t wifi_event_id_t;

typedef int arduino_event_id_t;
typedef int WiFiEvent_t;
typedef struct { int dummy; } arduino_event_info_t;
typedef arduino_event_info_t WiFiEventInfo_t;
#define ARDUINO_EVENT_WIFI_STA_GOT_IP 7
#define ARDUINO_EVENT_WIFI_STA_DISCONNECTED 5
#define ARDUINO_EVENT_WIFI_AP_STACONNECTED 12
#define ARDUINO_EVENT_WIFI_AP_STADISCONNECTED 13

class WiFiClass {
public:
    bool mode(wifi_mode_t m) { _mode = m; return true; }
    wifi_mode_t getMode() { return _mode; }
    wl_status_t begin(const char *ssid = nullptr, const char *pass = nullptr, int32_t channel = 0,
                      const uint8_t *bssid = nullptr, bool connect = true) { return WL_DISCONNECTED; }
    wl_status_t begin(const String &ssid, const String &pass = String()) { return WL_DISCONNECTED; }
    bool disconnect(bool wifioff = false, bool eraseap = false) { return true; }
    bool reconnect() { return false; }
    bool isConnected() { return false; }
    wl_status_t status() { return WL_DISCONNECTED; }
    uint8_t waitForConnectResult(unsigned long timeout = 60000) { return WL_DISCONNECTED; }
    bool config(IPAddress ip, IPAddress gw = IPAddress(), IPAddress mask = IPAddress(), IPAddress dns1 = IPAddress(),
                IPAddress dns2 = IPAddress()) { return true; }
    bool setHostname(const char *) { return true; }
    const char *getHostname() { return "bruce-sim"; }
    bool setSleep(bool) { return true; }
    bool setTxPower(wifi_power_t) { return true; }
    bool setAutoReconnect(bool) { return true; }
    void persistent(bool) {}
    bool enableSTA(bool) { return true; }
    bool enableAP(bool) { return true; }
    IPAddress localIP() { return IPAddress(); }
    IPAddress subnetMask() { return IPAddress(); }
    IPAddress gatewayIP() { return IPAddress(); }
    IPAddress dnsIP(uint8_t n = 0) { return IPAddress(); }
    IPAddress broadcastIP() { return IPAddress(); }
    IPAddress networkID() { return IPAddress(); }
    String macAddress() { return String("DE:C0:DE:B2:06:00"); }
    uint8_t *macAddress(uint8_t *mac) { static const uint8_t m[6] = {0xDE, 0xC0, 0xDE, 0xB2, 0x06, 0x00}; memcpy(mac, m, 6); return mac; }
    String SSID() { return String(); }
    String psk() { return String(); }
    String BSSIDstr() { return String(); }
    uint8_t *BSSID() { static uint8_t b[6]; return b; }
    int8_t RSSI() { return 0; }
    int32_t channel() { return 1; }
    int hostByName(const char *, IPAddress &) { return 0; }

    int16_t scanNetworks(bool async = false, bool show_hidden = false, bool passive = false,
                         uint32_t max_ms_per_chan = 300, uint8_t channel = 0, const char *ssid = nullptr,
                         const uint8_t *bssid = nullptr) { return 0; }
    int16_t scanComplete() { return 0; }
    void scanDelete() {}
    String SSID(uint8_t) { return String(); }
    wifi_auth_mode_t encryptionType(uint8_t) { return WIFI_AUTH_OPEN; }
    int32_t RSSI(uint8_t) { return 0; }
    uint8_t *BSSID(uint8_t) { static uint8_t b[6]; return b; }
    String BSSIDstr(uint8_t) { return String(); }
    int32_t channel(uint8_t) { return 1; }

    bool softAP(const char *ssid, const char *pass = nullptr, int channel = 1, int hidden = 0, int max_conn = 4,
                bool ftm = false) { return true; }
    bool softAP(const String &ssid, const String &pass = String(), int channel = 1, int hidden = 0,
                int max_conn = 4) { return true; }
    bool softAPConfig(IPAddress ip, IPAddress gw, IPAddress mask, IPAddress dhcp = IPAddress()) { return true; }
    bool softAPdisconnect(bool wifioff = false) { return true; }
    uint8_t softAPgetStationNum() { return 0; }
    IPAddress softAPIP() { return IPAddress(172, 0, 0, 1); }
    String softAPmacAddress() { return macAddress(); }
    uint8_t *softAPmacAddress(uint8_t *mac) { return macAddress(mac); }
    String softAPSSID() { return String(); }
    template <typename F> int onEvent(F, int event = 0) { return 0; }
    void removeEvent(int) {}

    struct {
        bool started() { return false; }
        IPAddress localIP() { return IPAddress(); }
    } AP, STA;

private:
    wifi_mode_t _mode = WIFI_MODE_NULL;
};
extern WiFiClass WiFi;
