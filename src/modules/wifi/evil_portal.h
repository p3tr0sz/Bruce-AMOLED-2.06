#ifndef __EVIL_PORTAL_H__
#define __EVIL_PORTAL_H__

#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <freertos/semphr.h>
#include <globals.h>
#include <WiFiType.h>

class EvilPortal {
    class CaptiveRequestHandler : public AsyncWebHandler {
    public:
        CaptiveRequestHandler(EvilPortal *portal) : _portal(portal) {}
        virtual ~CaptiveRequestHandler() { _portal = nullptr; }
        bool canHandle(AsyncWebServerRequest *request) { return true; }
        void handleRequest(AsyncWebServerRequest *request);

    private:
        EvilPortal *_portal;
    };

public:
    EvilPortal(
        String tssid = "", uint8_t channel = 6, bool deauth = false, bool verifyPwd = false,
        bool autoMode = false, bool backgroundMode = false, String templateFile = ""
    );
    ~EvilPortal();

    bool setup(void);
    void beginAP(void);
    void setupRoutes(void);
    void loop(void);
    void processRequests(void);

    bool hasCredentials();
    String getCapturedSSID();
    String getCapturedPassword();

    DNSServer &getDNSServer() { return *dnsServer; }
    AsyncWebServer &getWebServer() { return webServer; }
    String getApName() { return apName; }
    uint8_t getChannel() { return _channel; }
    bool isBackgroundMode() { return _backgroundMode; }

    void setBaseDuration(uint16_t seconds);
    void setExtendedDuration(uint16_t seconds);
    void checkAndExtendDuration();
    bool hasRecentActivity();
    bool hasRecentPageView();
    void recordPageView();
    bool shouldTerminate();

private:
    String apName = "Free Wifi";
    uint8_t _channel;
    bool _deauth;
    bool isDeauthHeld = false;
    bool _verifyPwd;
    bool _autoMode;
    bool _backgroundMode;
    String _autoTemplateFile;

    wifi_mode_t _originalWifiMode;
    bool _wifiWasConnected;

    AsyncWebServer webServer;

    DNSServer *dnsServer = nullptr;
    IPAddress apGateway;

    String outputFile = "default_creds.csv";

    String htmlPage;
    String htmlFileName;
    bool isDefaultHtml = true;
    FS *fsHtmlFile;

    String lastCred;
    int totalCapturedCredentials = 0;
    int previousTotalCapturedCredentials = -1;
    String capturedCredentialsHtml = "";
    bool verifyPass = false;
    bool _pendingWifiRestart = false;

    // Lightweight fix for the AsyncTCP-callback race on lastCred/
    // capturedCredentialsHtml/totalCapturedCredentials (credsController,
    // called from the AsyncTCP task, mutates them while the main task's
    // printLastCapturedCredential()/creds_GET() read and mutate them too):
    // guard every access with a small mutex rather than redesigning the
    // data flow.
    SemaphoreHandle_t _credsMutex = nullptr;
    StaticSemaphore_t _credsMutexBuffer;
    struct CredsGuard {
        EvilPortal *self;
        bool held = false;
        explicit CredsGuard(EvilPortal *s) : self(s) {
            if (!self->_credsMutex) {
                self->_credsMutex = xSemaphoreCreateMutexStatic(&self->_credsMutexBuffer);
            }
            if (self->_credsMutex) {
                held = xSemaphoreTake(self->_credsMutex, pdMS_TO_TICKS(100)) == pdTRUE;
            }
        }
        ~CredsGuard() {
            if (held) { xSemaphoreGive(self->_credsMutex); }
        }
    };

    CaptiveRequestHandler *_captiveHandler = nullptr;

    uint16_t _baseDurationSec = 15;
    uint16_t _extendedDurationSec = 60;
    unsigned long _lastActivityTime = 0;
    bool _durationExtended = false;
    unsigned long _launchTime = 0;
    unsigned long _lastPageViewTime = 0;

    void portalController(AsyncWebServerRequest *request);
    void credsController(AsyncWebServerRequest *request);

    bool verifyCreds(String &Ssid, String &Password);
    void restartWiFi(bool reset = true);
    void resetCapturedCredentials(void);
    void printDeauthStatus(void);
    void printLastCapturedCredential(void);
    void loadCustomHtml(void);
    bool loadCustomHtmlFromPath(const String &path);
    void loadDefaultHtml(void);
    void loadDefaultHtml_one(void);
    String wifiLoadPage(void);
    void saveToCSV(const String &csvLine, bool IsAPname = false);
    void drawScreen(void);

    String getHtmlTemplate(const String &body);
    String creds_GET(void);
    String ssid_GET(void);
    String ssid_POST(void);

    void apName_from_keyboard(void);
};

#endif
