#pragma once

#include <QString>
#include <QStringList>

enum class UsbTrouble
{
    None,
    Unreachable,
    WrongPc,
    NotPaired,
    OldPc,
    NotAllowed,
    DriverMissing,
    DriverBroken,
    TooMany,
    AlreadyThere,
    Refused,
    DriverFailed,
    TimedOut,
    NoAccess,
    InUseHere,
    MountedBySystem,
    DeviceTrouble,
    OpenInWindows,
    EjectUnreachable,
    EjectFailed,
    LetGo,
};

namespace UsbWords {

QString size(quint64 bytes);
QString shortcut();
QString title(UsbTrouble trouble, const QString &pc);
QString text(UsbTrouble trouble, const QString &name, const QString &pc, const QStringList &users);

QString pluggedIn(const QString &name, bool charging);
QString gettingReady(const QString &name);
QString nowThere(const QString &name);
QString givingBack(const QString &name);
QString backHere(const QString &name);
QString nothingHere();
QString tethering(const QString &name);

}
