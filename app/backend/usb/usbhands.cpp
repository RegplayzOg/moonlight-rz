#include "usbhands.h"

#include "../files/filelinks.h"
#include "../identitymanager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

#include <cerrno>

static constexpr int SETTLE_MS = 300;
static constexpr int TRIES = 5;

static std::vector<std::string> neededPlaces()
{
    std::vector<std::string> places { QDir::homePath().toStdString(), QCoreApplication::applicationFilePath().toStdString() };
    QByteArray image = qgetenv("APPIMAGE");
    if (!image.isEmpty()) {
        places.push_back(image.toStdString());
    }
    return places;
}

UsbRealHands::UsbRealHands()
    : m_Scout(std::string(), neededPlaces())
    , m_Certificate(IdentityManager::get()->getCertificate().toStdString())
    , m_Key(IdentityManager::get()->getPrivateKey().toStdString())
{
}

std::vector<UsbFound> UsbRealHands::look()
{
    return m_Scout.look();
}

bool UsbRealHands::present(const UsbFound &found)
{
    return QFileInfo::exists(QString::fromStdString(found.node));
}

UsbRoute UsbRealHands::route(const QString &uuid)
{
    PcLink link = FileLinks::get()->link(uuid);
    UsbRoute route;
    route.host = link.host.toStdString();
    route.port = link.port;
    route.pinned = link.certificate.toDer().toStdString();
    route.certificate = m_Certificate;
    route.key = m_Key;
    return route;
}

bool UsbRealHands::chunk(const UsbFound &found, uint32_t &bytes)
{
    return m_Scout.chunk(found.port, bytes);
}

UsbRelease::Result UsbRealHands::release(const UsbFound &found, const UsbBell &stop, QStringList &users)
{
    if (found.kind == UsbFound::Storage) {
        return UsbRelease::storage(m_Scout, found, stop, users);
    }
    if (found.kind == UsbFound::Phone) {
        UsbRelease::phone(found);
    }
    return stop.rung() ? UsbRelease::Stopped : UsbRelease::Free;
}

std::unique_ptr<UsbPort> UsbRealHands::take(const UsbFound &found, int &fault, QStringList &users)
{
    std::unique_ptr<UsbfsPort> port = UsbfsPort::open(found.node, fault);
    if (!port) {
        return nullptr;
    }
    port->setBusid(found.port);
    UsbBell pause;
    for (int i = 0; i < TRIES; i++) {
        fault = port->take();
        if (fault != -EBUSY) {
            break;
        }
        pause.wait(SETTLE_MS);
    }
    if (fault != 0) {
        users = UsbRelease::users({ found.node });
        users.removeAll(QFileInfo(QCoreApplication::applicationFilePath()).fileName().left(15));
        return nullptr;
    }
    return port;
}

void UsbRealHands::giveBack(std::unique_ptr<UsbPort> port, const UsbFound &found)
{
    static_cast<UsbfsPort *>(port.get())->giveBack(found.kind == UsbFound::Storage);
}

void UsbRealHands::reconnect(const UsbFound &found)
{
    UsbfsPort::reconnect(found.node);
}
