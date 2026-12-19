#include "wifi_provision.h"
#include "../lib/TFT_eSPI_QRcode/src/qrcode.h"
#include "core/config.h"
#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/utils.h"
#include "core/wifi/webInterface.h"
#include "core/wifi/wifi_common.h"
#include <DNSServer.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>
#include <esp_random.h>

namespace {

constexpr const char *AP_SSID = "Bruce-Setup";
constexpr uint32_t CONNECT_TIMEOUT_MS = 20000;
constexpr uint32_t SCAN_STALE_MS = 20000;

enum ProvState { PROV_WAITING, PROV_CONNECTING, PROV_CONNECTED, PROV_FAILED };

// Shared between the async_tcp handlers and the UI loop, which does the actual WiFi.begin().
struct Shared {
    SemaphoreHandle_t lock = nullptr;
    volatile ProvState state = PROV_WAITING;
    bool hasPending = false;
    String pendingSsid, pendingPass;
    String targetSsid, resultIp;
    uint32_t lastScanMs = 0;
} sh;

struct Guard {
    Guard() { xSemaphoreTake(sh.lock, portMAX_DELAY); }
    ~Guard() { xSemaphoreGive(sh.lock); }
};

String jsonStr(const String &s) {
    String o = "\"";
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') {
            o += '\\';
            o += c;
        } else if ((uint8_t)c < 0x20) {
            char b[8];
            snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else {
            o += c;
        }
    }
    return o + "\"";
}

const char PAGE[] PROGMEM =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'><title>Bruce Wi-Fi setup</title>"
    "<style>*{box-sizing:border-box}body{margin:0;font:16px/1.4 system-ui,sans-serif;background:#111;"
    "color:#eee;padding:18px}h1{font-size:20px;margin:0 0 4px}.sub{color:#9a9a9a;margin:0 0 18px}"
    "ul{list-style:none;padding:0;margin:0}li{background:#1c1c1e;border-radius:12px;padding:14px 16px;"
    "margin-bottom:8px;display:flex;justify-content:space-between;cursor:pointer}"
    "li .s{color:#9a9a9a;font-size:14px}input,button{width:100%;font:16px inherit;padding:14px;"
    "border-radius:12px;border:0;margin-top:8px}input{background:#1c1c1e;color:#eee}"
    "button{background:#0a84ff;color:#fff;font-weight:600}button.sec{background:#2c2c2e}"
    ".hide{display:none}.msg{text-align:center;padding:24px 0}.big{font-size:42px}"
    ".ok{color:#30d158}.err{color:#ff453a}</style></head><body>"
    "<h1>Connect your device</h1><p class=sub id=sub>Pick your Wi-Fi network.</p><ul id=list></ul>"
    "<div id=form class=hide><input id=pass type=password placeholder='Wi-Fi password' autocomplete=off>"
    "<button id=go>Connect</button><button class=sec id=back>Back</button></div>"
    "<div id=result class='msg hide'></div><script>"
    "var list=document.getElementById('list'),sub=document.getElementById('sub'),"
    "form=document.getElementById('form'),result=document.getElementById('result'),"
    "pass=document.getElementById('pass'),sel=null,poll=null;"
    "function scan(){fetch('/prov/scan').then(r=>r.json()).then(d=>{"
    "if(!result.classList.contains('hide')||!form.classList.contains('hide'))return;"
    "list.innerHTML='';d.networks.forEach(function(n){var li=document.createElement('li');"
    "li.innerHTML='<span class=n></span><span class=s></span>';li.querySelector('.n').textContent=n.ssid;"
    "li.querySelector('.s').textContent=(n.open?'open ':'\\uD83D\\uDD12 ')+n.rssi+' dBm';"
    "li.onclick=function(){pick(n)};list.appendChild(li)});"
    "sub.textContent=d.networks.length?'Pick your Wi-Fi network.':(d.scanning?'Scanning\\u2026':'No networks found. Retrying\\u2026');});}"
    "function pick(n){sel=n;form.classList.remove('hide');list.classList.add('hide');sub.textContent=n.ssid;"
    "pass.value='';pass.classList.toggle('hide',n.open);if(!n.open)pass.focus();}"
    "document.getElementById('back').onclick=function(){sel=null;form.classList.add('hide');"
    "list.classList.remove('hide');sub.textContent='Pick your Wi-Fi network.';};"
    "document.getElementById('go').onclick=function(){if(!sel)return;"
    "var b=new URLSearchParams();b.set('ssid',sel.ssid);b.set('pass',pass.value);"
    "fetch('/prov/connect',{method:'POST',body:b}).then(function(r){if(!r.ok){alert('Password must be 8-63 characters.');return;}show('connecting');"
    "if(poll)clearInterval(poll);poll=setInterval(status,1500);status();});};"
    "function status(){fetch('/prov/status').then(r=>r.json()).then(d=>{"
    "if(d.state==='connected'){clearInterval(poll);show('connected');}"
    "else if(d.state==='failed'){clearInterval(poll);show('failed');}}).catch(function(){});}"
    "function show(st){form.classList.add('hide');list.classList.add('hide');sub.classList.add('hide');"
    "result.classList.remove('hide');"
    "if(st==='connecting')result.innerHTML='<div class=big>\\u23F3</div><p>Connecting\\u2026</p>';"
    "else if(st==='connected')result.innerHTML=\"<div class='big ok'>\\u2713</div><p>Connected. You can close this page.</p>\";"
    "else result.innerHTML=\"<div class='big err'>\\u2715</div><p>Could not connect.</p><button class=sec onclick='location.reload()'>Try again</button>\";}"
    "scan();setInterval(scan,2000);</script></body></html>";

void handleScan(AsyncWebServerRequest *request) {
    int n = WiFi.scanComplete();
    bool scanning = (n == WIFI_SCAN_RUNNING);
    uint32_t now = millis();
    bool stale, connecting;
    {
        Guard g;
        stale = (now - sh.lastScanMs) > SCAN_STALE_MS;
        connecting = sh.hasPending || sh.state == PROV_CONNECTING;
    }
    // a scan started while the station is joining can abort the join: hold off until it is done
    if (connecting) {
        stale = false;
        if (n == WIFI_SCAN_FAILED) n = 0;
    }

    String out = "{\"scanning\":";
    if (n >= 0) {
        String body;
        bool first = true;
        std::vector<String> seen;
        for (int i = 0; i < n; i++) {
            String ssid = WiFi.SSID(i);
            if (ssid.length() == 0) continue;
            bool dup = false;
            for (const auto &s : seen)
                if (s == ssid) dup = true;
            if (dup) continue;
            seen.push_back(ssid);
            if (!first) body += ",";
            first = false;
            body += "{\"ssid\":" + jsonStr(ssid) + ",\"rssi\":" + String(WiFi.RSSI(i)) +
                    ",\"open\":" + (WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "true" : "false") + "}";
        }
        out += "false,\"networks\":[" + body + "]}";
        if (stale) { // results are old: hand these out and start a fresh scan for the next poll
            WiFi.scanDelete();
            WiFi.scanNetworks(true);
            Guard g;
            sh.lastScanMs = now;
        }
    } else {
        if (n == WIFI_SCAN_FAILED) {
            WiFi.scanNetworks(true);
            scanning = true;
            Guard g;
            sh.lastScanMs = now;
        }
        out += String(scanning ? "true" : "false") + ",\"networks\":[]}";
    }
    request->send(200, "application/json", out);
}

void handleConnect(AsyncWebServerRequest *request) {
    if (!request->hasArg("ssid") || request->arg("ssid").length() == 0 || request->arg("ssid").length() > 32) {
        request->send(400, "application/json", "{\"ok\":false}");
        return;
    }
    const String pass = request->hasArg("pass") ? request->arg("pass") : String();
    if (pass.length() > 0 && (pass.length() < 8 || pass.length() > 63)) { // WPA passphrase is 8-63 chars
        request->send(400, "application/json", "{\"ok\":false,\"error\":\"password must be 8-63 characters\"}");
        return;
    }
    {
        Guard g;
        sh.pendingSsid = request->arg("ssid");
        sh.pendingPass = pass;
        sh.targetSsid = sh.pendingSsid;
        sh.resultIp = "";
        sh.hasPending = true;
        sh.state = PROV_CONNECTING;
    }
    request->send(200, "application/json", "{\"ok\":true}");
}

void handleStatus(AsyncWebServerRequest *request) {
    String state, ssid, ip;
    {
        Guard g;
        switch (sh.state) {
            case PROV_CONNECTING: state = "connecting"; break;
            case PROV_CONNECTED: state = "connected"; break;
            case PROV_FAILED: state = "failed"; break;
            default: state = "waiting";
        }
        ssid = sh.targetSsid;
        ip = sh.resultIp;
    }
    request->send(
        200, "application/json", "{\"state\":" + jsonStr(state) + ",\"ssid\":" + jsonStr(ssid) + ",\"ip\":" + jsonStr(ip) + "}"
    );
}

void drawQr(const String &payload) {
#ifndef USE_DUMMY_TFT
    tft.fillScreen(bruceConfig.bgColor);
    QRcode qrcode(&tft);
    qrcode.init();
    qrcode.create(payload);
#endif
}

void drawInfo(const String &pin, const char *footer) {
    drawMainBorderWithTitle("PHONE WI-FI SETUP");
    padprintln("");
    padprintln("1. Join Wi-Fi:");
    padprintln(String("   ") + AP_SSID);
    padprintln("2. PIN: " + pin);
    padprintln("3. Open any page");
    padprintln("");
    padprintln(footer);
}

} // namespace

void wifiProvisionFromPhone() {
    if (!sh.lock) sh.lock = xSemaphoreCreateMutex();
    {
        Guard g;
        sh.state = PROV_WAITING;
        sh.hasPending = false;
        sh.targetSsid = sh.resultIp = "";
        sh.lastScanMs = 0;
    }

    cleanlyStopWebUiForWiFiFeature();

    char pin[9];
    for (int i = 0; i < 8; i++) pin[i] = '0' + (esp_random() % 10);
    pin[8] = 0;

    WiFi.mode(WIFI_AP_STA);
    IPAddress gw(192, 168, 4, 1);
    WiFi.softAPConfig(gw, gw, IPAddress(255, 255, 255, 0));
    if (!WiFi.softAP(AP_SSID, pin, 1, 0, 4)) {
        displayError("Could not start setup AP", true);
        WiFi.mode(WIFI_MODE_NULL);
        return;
    }

    DNSServer dns;
    dns.start(53, "*", gw);

    AsyncWebServer *server = new AsyncWebServer(80);
    server->on("/prov/scan", HTTP_GET, handleScan);
    server->on("/prov/connect", HTTP_POST, handleConnect);
    server->on("/prov/status", HTTP_GET, handleStatus);
    // every other URL (phone captive-portal probes included) gets the setup page
    server->onNotFound([](AsyncWebServerRequest *r) { r->send_P(200, "text/html", PAGE); });
    server->on("/", HTTP_GET, [](AsyncWebServerRequest *r) { r->send_P(200, "text/html", PAGE); });
    server->begin();

    const String payload = String("WIFI:T:WPA;S:") + AP_SSID + ";P:" + pin + ";;";
    bool showQr = true;
    bool redraw = true;
    bool success = false;

    while (true) {
        dns.processNextRequest();
        if (check(EscPress)) break;
        if (check(SelPress)) {
            showQr = !showQr;
            redraw = true;
        }

        if (redraw) {
            if (showQr) drawQr(payload);
            else drawInfo(pin, "SEL: QR  ESC: cancel");
            redraw = false;
        }

        String ssid, pass;
        bool go = false;
        {
            Guard g;
            if (sh.hasPending) {
                ssid = sh.pendingSsid;
                pass = sh.pendingPass;
                sh.hasPending = false;
                go = true;
            }
        }

        if (go) {
            drawMainBorderWithTitle("PHONE WI-FI SETUP");
            padprintln("");
            padprintln("Joining:");
            padprintln(ssid);
            WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);
            uint32_t start = millis();
            bool cancelled = false;
            while (!WiFi.isConnected() && millis() - start < CONNECT_TIMEOUT_MS) {
                dns.processNextRequest();
                if (check(EscPress)) {
                    cancelled = true;
                    break;
                }
                vTaskDelay(100 / portTICK_PERIOD_MS);
            }
            if (WiFi.isConnected()) {
                wifiConnected = true;
                wifiIP = WiFi.localIP().toString();
                bruceConfig.addWifiCredential(ssid, pass);
                {
                    Guard g;
                    sh.resultIp = wifiIP;
                    sh.state = PROV_CONNECTED;
                }
                displaySuccess("Connected: " + ssid, true);
                // keep the page's status poll answerable for a moment before the AP goes away
                uint32_t t = millis();
                while (millis() - t < 4000) {
                    dns.processNextRequest();
                    vTaskDelay(50 / portTICK_PERIOD_MS);
                }
                success = true;
                break;
            }
            WiFi.disconnect(false);
            {
                Guard g;
                sh.state = PROV_FAILED;
            }
            if (cancelled) break; // Esc while joining leaves the setup, same as Esc on the QR screen
            displayError("Could not join " + ssid, true);
            {
                Guard g;
                sh.state = PROV_WAITING;
            }
            redraw = true;
        }
        vTaskDelay(100 / portTICK_PERIOD_MS);
    }

    dns.stop();
    server->end();
    delete server;
    WiFi.softAPdisconnect(true);
    WiFi.scanDelete();
    if (success) WiFi.mode(WIFI_STA);
    else WiFi.mode(WIFI_MODE_NULL);
    tft.fillScreen(bruceConfig.bgColor);
}
