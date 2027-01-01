#pragma once

#include "usbpipe.h"
#include "usbport.h"
#include "usbrelease.h"
#include "usbscout.h"
#include "usbtls.h"

#include <QString>
#include <QStringList>

#include <memory>

class UsbHands
{
public:
    virtual ~UsbHands() = default;

    virtual std::vector<UsbFound> look() = 0;
    virtual bool present(const UsbFound &found) = 0;
    virtual UsbRoute route(const QString &uuid) = 0;
    virtual bool chunk(const UsbFound &found, uint32_t &bytes) = 0;
    virtual UsbRelease::Result release(const UsbFound &found, const UsbBell &stop, QStringList &users) = 0;
    virtual std::unique_ptr<UsbPort> take(const UsbFound &found, int &fault, QStringList &users) = 0;
    virtual void giveBack(std::unique_ptr<UsbPort> port, const UsbFound &found) = 0;
    virtual void reconnect(const UsbFound &found) = 0;
};

class UsbRealHands : public UsbHands
{
public:
    UsbRealHands();

    std::vector<UsbFound> look() override;
    bool present(const UsbFound &found) override;
    UsbRoute route(const QString &uuid) override;
    bool chunk(const UsbFound &found, uint32_t &bytes) override;
    UsbRelease::Result release(const UsbFound &found, const UsbBell &stop, QStringList &users) override;
    std::unique_ptr<UsbPort> take(const UsbFound &found, int &fault, QStringList &users) override;
    void giveBack(std::unique_ptr<UsbPort> port, const UsbFound &found) override;
    void reconnect(const UsbFound &found) override;

private:
    UsbScout m_Scout;
    std::string m_Certificate;
    std::string m_Key;
};
