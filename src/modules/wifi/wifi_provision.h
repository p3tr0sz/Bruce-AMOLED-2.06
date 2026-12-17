#pragma once

// Join Wi-Fi from a phone: the device raises a short-lived WPA2 access point ("Bruce-Setup", random
// 8-digit PIN as its passphrase) and shows a QR code for it. Scanning the QR joins the phone to the
// AP, a captive page lists the networks the device can see, the password is typed on the phone, and
// the device joins and remembers the network. Esc cancels.
void wifiProvisionFromPhone();
