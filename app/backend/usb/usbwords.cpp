#include "usbwords.h"

#include <QCoreApplication>
#include <QLocale>

namespace UsbWords {

static QString say(const char *text)
{
    return QCoreApplication::translate("Usb", text);
}

QString size(quint64 bytes)
{
    if (bytes == 0) {
        return {};
    }
    static const char *const units[] = { "MB", "GB", "TB" };
    double value = double(bytes) / 1e6;
    int unit = 0;
    while (value >= 999.5 && unit < 2) {
        value /= 1000.0;
        unit++;
    }
    return QLocale().toString(value, 'f', value < 9.95 && unit > 0 ? 1 : 0) + ' ' + units[unit];
}

QString shortcut()
{
    return QStringLiteral("Ctrl+Alt+Shift+U");
}

QString title(UsbTrouble trouble, const QString &pc)
{
    switch (trouble) {
    case UsbTrouble::None:
        return {};
    case UsbTrouble::Unreachable:
    case UsbTrouble::EjectUnreachable:
        return say(QT_TRANSLATE_NOOP("Usb", "%1 does not answer")).arg(pc);
    case UsbTrouble::WrongPc:
        return say(QT_TRANSLATE_NOOP("Usb", "A different PC answered"));
    case UsbTrouble::NotPaired:
        return say(QT_TRANSLATE_NOOP("Usb", "Not paired any more"));
    case UsbTrouble::OldPc:
        return say(QT_TRANSLATE_NOOP("Usb", "%1 needs a newer rzgs")).arg(pc);
    case UsbTrouble::NotAllowed:
        return say(QT_TRANSLATE_NOOP("Usb", "Not turned on yet"));
    case UsbTrouble::DriverMissing:
        return say(QT_TRANSLATE_NOOP("Usb", "The USB driver is missing on %1")).arg(pc);
    case UsbTrouble::DriverBroken:
        return say(QT_TRANSLATE_NOOP("Usb", "The USB driver on %1 does not work")).arg(pc);
    case UsbTrouble::TooMany:
        return say(QT_TRANSLATE_NOOP("Usb", "Too many devices"));
    case UsbTrouble::AlreadyThere:
    case UsbTrouble::Refused:
    case UsbTrouble::DriverFailed:
        return say(QT_TRANSLATE_NOOP("Usb", "%1 could not plug it in")).arg(pc);
    case UsbTrouble::TimedOut:
        return say(QT_TRANSLATE_NOOP("Usb", "%1 took too long")).arg(pc);
    case UsbTrouble::EjectFailed:
        return say(QT_TRANSLATE_NOOP("Usb", "Windows could not eject it"));
    case UsbTrouble::NoAccess:
        return say(QT_TRANSLATE_NOOP("Usb", "Your laptop has to allow this first"));
    case UsbTrouble::InUseHere:
    case UsbTrouble::MountedBySystem:
        return say(QT_TRANSLATE_NOOP("Usb", "Still in use on this laptop"));
    case UsbTrouble::DeviceTrouble:
        return say(QT_TRANSLATE_NOOP("Usb", "The device does not answer"));
    case UsbTrouble::OpenInWindows:
        return say(QT_TRANSLATE_NOOP("Usb", "Windows still uses it"));
    case UsbTrouble::LetGo:
        return say(QT_TRANSLATE_NOOP("Usb", "Removed on %1")).arg(pc);
    }
    return {};
}

QString text(UsbTrouble trouble, const QString &name, const QString &pc, const QStringList &users)
{
    switch (trouble) {
    case UsbTrouble::None:
        return {};
    case UsbTrouble::Unreachable:
        return say(QT_TRANSLATE_NOOP("Usb", "Make sure the PC is on and rzgs is running, then try again."));
    case UsbTrouble::EjectUnreachable:
        return say(QT_TRANSLATE_NOOP("Usb", "Windows could not be asked to let go of %1 first.")).arg(name);
    case UsbTrouble::WrongPc:
        return say(QT_TRANSLATE_NOOP("Usb", "Nothing was shared. If the PC was set up anew, delete it here and pair again."));
    case UsbTrouble::NotPaired:
        return say(QT_TRANSLATE_NOOP("Usb", "Pair with %1 again, then try once more.")).arg(pc);
    case UsbTrouble::OldPc:
        return say(QT_TRANSLATE_NOOP("Usb", "USB devices need the newest rzgs on a Windows PC. Update rzgs there, then come back."));
    case UsbTrouble::NotAllowed:
        return say(QT_TRANSLATE_NOOP("Usb", "In the rzgs app on the PC, open this device and turn on \"Plug its USB devices into this PC\"."));
    case UsbTrouble::DriverMissing:
        return say(QT_TRANSLATE_NOOP("Usb", "In the rzgs app on the PC, install the USB driver. This is needed only once."));
    case UsbTrouble::DriverBroken:
        return say(QT_TRANSLATE_NOOP("Usb", "In the rzgs app on the PC, install the USB driver again, then restart the PC."));
    case UsbTrouble::TooMany:
        return say(QT_TRANSLATE_NOOP("Usb", "%1 takes 8 devices at once. Give one back first.")).arg(pc);
    case UsbTrouble::AlreadyThere:
        return say(QT_TRANSLATE_NOOP("Usb", "The PC still holds an old connection of %1. Wait a minute, then try again.")).arg(name);
    case UsbTrouble::Refused:
    case UsbTrouble::DeviceTrouble:
        return say(QT_TRANSLATE_NOOP("Usb", "Unplug %1, plug it in again, then try once more.")).arg(name);
    case UsbTrouble::DriverFailed:
        return say(QT_TRANSLATE_NOOP("Usb", "The USB driver there did not accept %1. Try again. If it keeps happening, restart the PC.")).arg(name);
    case UsbTrouble::TimedOut:
        return say(QT_TRANSLATE_NOOP("Usb", "The USB driver there did not answer. Try again. If it keeps happening, restart the PC."));
    case UsbTrouble::EjectFailed:
        return say(QT_TRANSLATE_NOOP("Usb", "Close the files and windows that use %1 on the PC, then try again.")).arg(name);
    case UsbTrouble::NoAccess:
        return say(QT_TRANSLATE_NOOP("Usb", "Open USB devices in rzgc and choose Allow. This is needed only once."));
    case UsbTrouble::InUseHere:
        return users.isEmpty()
                ? say(QT_TRANSLATE_NOOP("Usb", "Close the files and windows that use %1, then try again.")).arg(name)
                : say(QT_TRANSLATE_NOOP("Usb", "%1 is open in: %2. Close it there, then try again.")).arg(name, users.join(QStringLiteral(", ")));
    case UsbTrouble::MountedBySystem:
        return say(QT_TRANSLATE_NOOP("Usb", "The system keeps %1 mounted. Unmount it first, then try again.")).arg(name);
    case UsbTrouble::OpenInWindows:
        return say(QT_TRANSLATE_NOOP("Usb", "A file or window on the PC still has %1 open. Close it there, then try again.")).arg(name);
    case UsbTrouble::LetGo:
        return say(QT_TRANSLATE_NOOP("Usb", "%1 is back on this laptop.")).arg(name);
    }
    return {};
}

QString pluggedIn(const QString &name, bool charging)
{
    if (charging) {
        return say(QT_TRANSLATE_NOOP("Usb", "%1 is only charging.\nOn the phone, choose File transfer to use it on the PC.")).arg(name);
    }
    return say(QT_TRANSLATE_NOOP("Usb", "%1 is plugged in.\nPress %2 to use it on the PC.")).arg(name, shortcut());
}

QString gettingReady(const QString &name)
{
    return say(QT_TRANSLATE_NOOP("Usb", "Getting %1 ready for the PC...")).arg(name);
}

QString nowThere(const QString &name)
{
    return say(QT_TRANSLATE_NOOP("Usb", "%1 is on the PC now.\n%2 gives it back.")).arg(name, shortcut());
}

QString givingBack(const QString &name)
{
    return say(QT_TRANSLATE_NOOP("Usb", "Ejecting %1 safely. Wait before you unplug it.")).arg(name);
}

QString backHere(const QString &name)
{
    return say(QT_TRANSLATE_NOOP("Usb", "%1 is back on this laptop.")).arg(name);
}

QString tethering(const QString &name)
{
    return say(QT_TRANSLATE_NOOP("Usb", "This laptop uses the internet of %1.\nTurn off USB tethering on the phone first.")).arg(name);
}

QString nothingHere()
{
    return say(QT_TRANSLATE_NOOP("Usb", "No USB stick or phone is plugged in."));
}

}
