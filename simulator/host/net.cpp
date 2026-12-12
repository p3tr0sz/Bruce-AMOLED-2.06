// Network singletons. No radio on the simulated board: see shim/net.
#include <ESPmDNS.h>
#include <ETH.h>
#include <WiFi.h>

WiFiClass WiFi;
MDNSResponder MDNS;
ETHClass ETH;
