#pragma once

#include "usbpipe.h"
#include "usbscout.h"

#include <QStringList>

class UsbRelease
{
public:
    enum Result
    {
        Free,
        Busy,
        Locked,
        Stopped,
    };

    static Result storage(const UsbScout &scout, const UsbFound &found, const UsbBell &stop, QStringList &users);
    static void phone(const UsbFound &found);
    static QStringList users(const std::vector<std::string> &places);
};
