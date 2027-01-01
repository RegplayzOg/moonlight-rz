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

static bool holds(const UsbShares::Device &device, const QString &uuid)
{
    return device.shared && device.uuid == uuid && (device.view.phase == UsbShare::Ready || device.view.phase == UsbShare::Ejecting);
}

QStringList Usb::heldBy(const QString &uuid) const
{
    QStringList names;
    const QList<UsbShares::Device> devices = UsbShares::get()->devices();
    for (const UsbShares::Device &device : devices) {
        if (holds(device, uuid)) {
            names << QString::fromStdString(device.found.name);
        }
    }
    return names;
}

void Usb::giveBackFrom(const QString &uuid)
{
    const QList<UsbShares::Device> devices = UsbShares::get()->devices();
    for (const UsbShares::Device &device : devices) {
        if (holds(device, uuid)) {
            UsbShares::get()->giveBack(QString::fromStdString(device.found.port), false);
        }
    }
}

QString Usb::stuck() const
{
    const QList<UsbShares::Device> devices = UsbShares::get()->devices();
    for (const UsbShares::Device &device : devices) {
        if (device.shared && device.view.phase == UsbShare::Ready && device.trouble != UsbTrouble::None) {
            QString pc = FileLinks::get()->link(device.uuid).name;
            return UsbWords::title(device.trouble, pc) + QStringLiteral(". ")
                    + UsbWords::text(device.trouble, QString::fromStdString(device.found.name), pc, device.users);
        }
    }
    return {};
}
