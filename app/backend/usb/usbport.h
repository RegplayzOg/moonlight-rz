#pragma once

#include "usbshape.h"
#include "usbwire.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct UsbPiece
{
    uint8_t endpoint = 0;
    UsbEndpointShape::Kind kind = UsbEndpointShape::Control;
    bool strict = false;
    bool tail = false;
    uint8_t *data = nullptr;
    uint32_t size = 0;
    int32_t status = 0;
    uint32_t actual = 0;
    void *owner = nullptr;

    alignas(8) unsigned char system[64] = {};
};

class UsbPort
{
public:
    virtual ~UsbPort() = default;

    virtual int handle() const = 0;
    virtual uint32_t events() const = 0;
    virtual const UsbShape &shape() const = 0;
    virtual UsbWire::Identity identity() const = 0;
    virtual int configuration() const = 0;
    virtual uint32_t largest() const = 0;
    virtual uint32_t budget() const = 0;

    virtual int send(UsbPiece &piece) = 0;
    virtual UsbPiece *reap(int &fault) = 0;
    virtual void discard(UsbPiece &piece) = 0;

    virtual int configure(int value) = 0;
    virtual int setSetting(uint8_t interface, uint8_t setting) = 0;
    virtual int unstall(uint8_t endpoint) = 0;
    virtual int reset() = 0;
    virtual int renew() = 0;

    bool used() const { return m_Used; }
    void setUsed(bool used) { m_Used = used; }

private:
    bool m_Used = false;
};

class UsbfsPort : public UsbPort
{
public:
    static std::unique_ptr<UsbfsPort> open(const std::string &node, int &fault);
    static std::unique_ptr<UsbfsPort> adopt(int fd, int &fault);
    static void reconnect(const std::string &node);
    ~UsbfsPort() override;

    UsbfsPort(const UsbfsPort &) = delete;
    UsbfsPort &operator=(const UsbfsPort &) = delete;

    int take();
    void giveBack(bool clean);
    void setBusid(const std::string &busid) { m_Busid = busid; }

    int handle() const override { return m_Fd; }
    uint32_t events() const override;
    const UsbShape &shape() const override { return m_Shape; }
    UsbWire::Identity identity() const override;
    int configuration() const override { return m_Configuration; }
    uint32_t largest() const override { return m_Largest; }
    uint32_t budget() const override { return m_Budget; }

    int send(UsbPiece &piece) override;
    UsbPiece *reap(int &fault) override;
    void discard(UsbPiece &piece) override;

    int configure(int value) override;
    int setSetting(uint8_t interface, uint8_t setting) override;
    int unstall(uint8_t endpoint) override;
    int reset() override;
    int renew() override;

private:
    explicit UsbfsPort(int fd);

    int start();
    int order(unsigned long request, void *argument) const;
    int activeConfiguration() const;
    int claim(uint8_t interface);
    void letGo();
    void connectDrivers();

    int m_Fd;
    UsbShape m_Shape;
    std::string m_Busid;
    std::vector<uint8_t> m_Claimed;
    int m_Configuration = 0;
    int m_Original = 0;
    uint32_t m_Bus = 0;
    uint32_t m_Device = 0;
    uint32_t m_Speed = 0;
    uint32_t m_Largest = 0;
    uint32_t m_Budget = 0;
};
