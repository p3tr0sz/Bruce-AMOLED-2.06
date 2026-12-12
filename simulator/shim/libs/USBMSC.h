#pragma once
#include "USB.h"
class USBMSC {
public:
    template <typename... A> bool begin(A...) { return false; }
    void end() {}
    template <typename... A> void vendorID(A...) {}
    template <typename... A> void productID(A...) {}
    template <typename... A> void productRevision(A...) {}
    template <typename... A> void onRead(A...) {}
    template <typename... A> void onWrite(A...) {}
    template <typename... A> void onStartStop(A...) {}
    template <typename... A> void mediaPresent(A...) {}
    template <typename... A> void isWritable(A...) {}
};
