#include "nvroute.h"

#include <QHostAddress>

#include <algorithm>

namespace {

enum Family
{
    FamilyIPv4,
    FamilyIPv6,
    FamilyName,
};

QHostAddress parseLiteral(const QString& host)
{
    QHostAddress address(host);

    bool mapped = false;
    quint32 v4 = address.toIPv4Address(&mapped);
    if (mapped && address.protocol() == QAbstractSocket::IPv6Protocol) {
        return QHostAddress(v4);
    }

    return address;
}

Family familyOf(const QString& host)
{
    switch (parseLiteral(host).protocol()) {
    case QAbstractSocket::IPv4Protocol:
        return FamilyIPv4;
    case QAbstractSocket::IPv6Protocol:
        return FamilyIPv6;
    default:
        return FamilyName;
    }
}

bool inSubnet(const QHostAddress& address, const char* network, int prefix)
{
    return address.isInSubnet(QHostAddress(QString::fromLatin1(network)), prefix);
}

}

NvRoute::Kind NvRoute::classify(const QString& host)
{
    QHostAddress address = parseLiteral(host);

    if (address.protocol() == QAbstractSocket::IPv4Protocol) {
        if (address.isLoopback() || address == QHostAddress(QHostAddress::AnyIPv4)) {
            return Loopback;
        }
        if (inSubnet(address, "100.64.0.0", 10)) {
            return Tailscale;
        }
        if (inSubnet(address, "10.0.0.0", 8) ||
                inSubnet(address, "172.16.0.0", 12) ||
                inSubnet(address, "192.168.0.0", 16) ||
                inSubnet(address, "169.254.0.0", 16)) {
            return Home;
        }
        return Internet;
    }

    if (address.protocol() == QAbstractSocket::IPv6Protocol) {
        if (address.isLoopback() || address == QHostAddress(QHostAddress::AnyIPv6)) {
            return Loopback;
        }
        if (inSubnet(address, "fd7a:115c:a1e0::", 48)) {
            return Tailscale;
        }
        if (inSubnet(address, "fe80::", 10) || inSubnet(address, "fc00::", 7)) {
            return Home;
        }
        return Internet;
    }

    QString name = host.toLower();
    while (name.endsWith('.')) {
        name.chop(1);
    }

    if (name.isEmpty() || name == "localhost" || name.endsWith(".localhost")) {
        return Loopback;
    }
    if (name.endsWith(".ts.net")) {
        return Tailscale;
    }
    if (name.endsWith(".local") || !name.contains('.')) {
        return Home;
    }
    return Internet;
}

bool NvRoute::allows(Choice choice, Kind kind)
{
    switch (choice) {
    case ChooseHome:
        return kind == Home;
    case ChooseTailscale:
        return kind == Tailscale;
    case ChooseInternet:
        return kind == Internet;
    default:
        return true;
    }
}

QString NvRoute::kindName(Kind kind)
{
    switch (kind) {
    case Home:
        return QStringLiteral("home");
    case Tailscale:
        return QStringLiteral("tailscale");
    case Internet:
        return QStringLiteral("internet");
    default:
        return QString();
    }
}

QString NvRoute::choiceName(Choice choice)
{
    switch (choice) {
    case ChooseHome:
        return kindName(Home);
    case ChooseTailscale:
        return kindName(Tailscale);
    case ChooseInternet:
        return kindName(Internet);
    default:
        return QStringLiteral("auto");
    }
}

NvRoute::Choice NvRoute::choiceFromName(const QString& name)
{
    for (Choice choice : { ChooseHome, ChooseTailscale, ChooseInternet }) {
        if (name == choiceName(choice)) {
            return choice;
        }
    }

    return ChooseAuto;
}

void NvRoute::restore(QVector<NvRoute>& routes, const NvAddress& address, bool manual)
{
    if (address.isNull() || classify(address.address()) == Loopback) {
        return;
    }

    for (NvRoute& route : routes) {
        if (route.address == address) {
            route.manual = route.manual || manual;
            return;
        }
    }

    routes.append(NvRoute(address, manual));
}

void NvRoute::remember(QVector<NvRoute>& routes, const NvAddress& address, bool manual)
{
    if (address.isNull() || classify(address.address()) == Loopback) {
        return;
    }

    bool known = std::any_of(routes.cbegin(), routes.cend(), [&address](const NvRoute& route) {
        return route.address == address;
    });

    if (!known && !manual) {
        Kind kind = classify(address.address());
        Family family = familyOf(address.address());

        routes.erase(std::remove_if(routes.begin(), routes.end(), [kind, family](const NvRoute& route) {
            return !route.manual &&
                    classify(route.address.address()) == kind &&
                    familyOf(route.address.address()) == family;
        }), routes.end());
    }

    restore(routes, address, manual);
}

QVector<NvAddress> NvRoute::order(const QVector<NvRoute>& routes, Choice choice, const NvAddress& active)
{
    QVector<NvRoute> candidates;

    if (!active.isNull() && allows(choice, classify(active.address()))) {
        candidates.append(NvRoute(active, false));
    }

    for (int i = routes.count() - 1; i >= 0; i--) {
        const NvRoute& route = routes.at(i);
        if (route.address != active && allows(choice, classify(route.address.address()))) {
            candidates.append(route);
        }
    }

    std::stable_sort(candidates.begin(), candidates.end(), [&active](const NvRoute& a, const NvRoute& b) {
        Kind kindA = classify(a.address.address());
        Kind kindB = classify(b.address.address());
        if (kindA != kindB) {
            return kindA < kindB;
        }
        if ((a.address == active) != (b.address == active)) {
            return a.address == active;
        }
        return a.manual && !b.manual;
    });

    QVector<NvAddress> addresses;
    addresses.reserve(candidates.count());
    for (const NvRoute& route : candidates) {
        addresses.append(route.address);
    }

    return addresses;
}
