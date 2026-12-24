#pragma once

#include "nvaddress.h"

#include <QString>
#include <QVector>

class NvRoute
{
public:
    enum Kind
    {
        Loopback,
        Home,
        Tailscale,
        Internet,
    };

    enum Choice
    {
        ChooseAuto,
        ChooseHome,
        ChooseTailscale,
        ChooseInternet,
    };

    NvRoute() : manual(false) {}

    NvRoute(const NvAddress& address, bool manual) : address(address), manual(manual) {}

    bool operator==(const NvRoute& other) const
    {
        return address == other.address && manual == other.manual;
    }

    bool operator!=(const NvRoute& other) const
    {
        return !operator==(other);
    }

    static Kind classify(const QString& host);

    static bool allows(Choice choice, Kind kind);

    static QString kindName(Kind kind);

    static QString choiceName(Choice choice);

    static Choice choiceFromName(const QString& name);

    static void remember(QVector<NvRoute>& routes, const NvAddress& address, bool manual);

    static void restore(QVector<NvRoute>& routes, const NvAddress& address, bool manual);

    static QVector<NvAddress> order(const QVector<NvRoute>& routes, Choice choice, const NvAddress& active);

    NvAddress address;
    bool manual;
};
