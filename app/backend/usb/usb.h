#pragma once

#include "usbaccess.h"

#include <QObject>
#include <QStringList>

class Usb : public QObject
{
    Q_OBJECT
    Q_PROPERTY(UsbAccess *access READ access CONSTANT)
    Q_PROPERTY(QStringList onPcs READ onPcs NOTIFY changed)

public:
    static Usb *get();
    static void registerTypes();
    static void begin();
    static void halt();

    UsbAccess *access() const { return UsbAccess::get(); }
    QStringList onPcs() const;

    Q_INVOKABLE void giveAllBack(bool force);
    Q_INVOKABLE QStringList heldBy(const QString &uuid) const;
    Q_INVOKABLE void giveBackFrom(const QString &uuid);
    Q_INVOKABLE QString stuck(const QString &uuid = QString()) const;

signals:
    void changed();

private:
    explicit Usb(QObject *parent);
};
