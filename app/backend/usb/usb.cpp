#include "usb.h"

#include "../files/filelinks.h"
#include "usbdesk.h"
#include "usbshares.h"

#include <QCoreApplication>
#include <QQmlEngine>

static constexpr int LEAVE_MS = 5000;

Usb::Usb(QObject *parent)
    : QObject(parent)
{
    connect(UsbShares::get(), &UsbShares::changed, this, &Usb::changed, Qt::QueuedConnection);
    connect(UsbAccess::get(), &UsbAccess::allowed, this, []() { UsbShares::get()->lookAgain(); });
}

Usb *Usb::get()
{
    static Usb *usb = new Usb(QCoreApplication::instance());
    return usb;
}

void Usb::registerTypes()
{
    qmlRegisterSingletonType<Usb>("Usb", 1, 0, "Usb", [](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(Usb::get(), QQmlEngine::CppOwnership);
        return Usb::get();
    });
    qmlRegisterType<UsbDesk>("Usb", 1, 0, "UsbDesk");
    qmlRegisterUncreatableType<UsbAccess>("Usb", 1, 0, "UsbAccess", QStringLiteral("use Usb.access"));
}

void Usb::begin()
{
    UsbShares *shares = UsbShares::get();
    QObject::connect(FileLinks::get(), &FileLinks::changed, shares, &UsbShares::wake, Qt::DirectConnection);
    QObject::connect(FileLinks::get(), &FileLinks::removed, shares, &UsbShares::forget, Qt::DirectConnection);
    shares->start(std::make_unique<UsbRealHands>());
}

void Usb::halt()
{
    UsbShares::get()->halt(LEAVE_MS);
}

QStringList Usb::onPcs() const
{
    return UsbShares::get()->onPcs();
}

void Usb::giveAllBack(bool force)
{
    const QList<UsbShares::Device> devices = UsbShares::get()->devices();
    for (const UsbShares::Device &device : devices) {
        if (device.shared) {
            UsbShares::get()->giveBack(QString::fromStdString(device.found.port), force);
        }
    }
}

QStringList Usb::heldBy(const QString &uuid) const
{
    return uuid.isEmpty() ? QStringList() : UsbShares::get()->onPcs(uuid);
}

void Usb::giveBackFrom(const QString &uuid)
{
    if (!uuid.isEmpty()) {
        UsbShares::get()->giveBackFrom(uuid);
    }
}

QString Usb::stuck(const QString &uuid) const
{
    const QList<UsbShares::Device> devices = UsbShares::get()->devices();
    for (const UsbShares::Device &device : devices) {
        bool asked = device.shared && (uuid.isEmpty() || device.uuid == uuid);
        if (asked && device.view.phase == UsbShare::Ready && device.trouble != UsbTrouble::None) {
            QString pc = FileLinks::get()->link(device.uuid).name;
            return UsbWords::title(device.trouble, pc) + QStringLiteral(". ")
                    + UsbWords::text(device.trouble, QString::fromStdString(device.found.name), pc, device.users);
        }
    }
    return {};
}
