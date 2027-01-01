#pragma once

#include "usbpipe.h"
#include "usbport.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <sys/epoll.h>
#include <utility>
#include <vector>

struct FakeDevice
{
    std::mutex lock;
    UsbBell bell;
    std::deque<UsbPiece *> flying;
    std::deque<UsbPiece *> landed;
    std::vector<std::string> calls;
    std::map<uint8_t, std::string> heard;
    std::vector<UsbPiece> sent;
    std::function<void(UsbPiece &)> answer;
    uint32_t largest = 1024 * 1024;
    uint32_t budget = 12 * 1024 * 1024;
    size_t memory = size_t(-1);
    size_t flyingBytes = 0;
    bool hold = false;
    bool stubborn = false;
    bool gone = false;

    std::vector<std::string> said()
    {
        std::lock_guard<std::mutex> guard(lock);
        return std::exchange(calls, {});
    }

    void leave()
    {
        std::lock_guard<std::mutex> guard(lock);
        gone = true;
        bell.ring();
    }

    void release()
    {
        std::lock_guard<std::mutex> guard(lock);
        hold = false;
        while (!flying.empty()) {
            finish(flying.front());
        }
    }

    void finish(UsbPiece *piece)
    {
        flying.erase(std::find(flying.begin(), flying.end(), piece));
        flyingBytes -= piece->size;
        landed.push_back(piece);
        bell.ring();
    }
};

class FakePort : public UsbPort
{
public:
    explicit FakePort(FakeDevice &device, std::string busid = "1-2")
        : m_Device(device)
        , m_Busid(std::move(busid))
        , m_Shape(UsbShape::read(descriptors().data(), descriptors().size()))
    {
    }

    static const std::vector<uint8_t> &descriptors()
    {
        static const std::vector<uint8_t> all {
            18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0x00, 0x01, 1, 2, 3, 1,
            9, 2, 46, 0, 1, 1, 0, 0x80, 50,
            9, 4, 0, 0, 4, 0xff, 0xff, 0x00, 0,
            7, 5, 0x81, 2, 0x00, 0x02, 0,
            7, 5, 0x02, 2, 0x00, 0x02, 0,
            7, 5, 0x83, 3, 0x40, 0x00, 4,
            7, 5, 0x84, 1, 0x00, 0x01, 1,
        };
        return all;
    }

    int handle() const override { return m_Device.bell.handle(); }
    uint32_t events() const override { return EPOLLIN; }
    const UsbShape &shape() const override { return m_Shape; }
    int configuration() const override { return 1; }
    uint32_t largest() const override { return m_Device.largest; }
    uint32_t budget() const override { return m_Device.budget; }

    UsbWire::Identity identity() const override
    {
        UsbWire::Identity one;
        one.path = "/sys/devices/fake/" + m_Busid;
        one.busid = m_Busid;
        one.bus = 1;
        one.device = 5;
        one.speed = 3;
        one.vendor = m_Shape.vendor;
        one.product = m_Shape.product;
        one.release = m_Shape.release;
        one.configuration = 1;
        one.configurations = 1;
        one.interfaces = 1;
        return one;
    }

    int send(UsbPiece &piece) override
    {
        std::lock_guard<std::mutex> guard(m_Device.lock);
        if (m_Device.gone) {
            return -ENODEV;
        }
        if (m_Device.flyingBytes + piece.size > m_Device.memory) {
            return -ENOMEM;
        }
        piece.status = 0;
        piece.actual = piece.kind == UsbEndpointShape::Control ? piece.size - 8 : piece.size;
        if (!(piece.endpoint & 0x80) && piece.kind != UsbEndpointShape::Control) {
            m_Device.heard[piece.endpoint].append(reinterpret_cast<char *>(piece.data), piece.size);
        }
        if (m_Device.answer) {
            m_Device.answer(piece);
        }
        m_Device.sent.push_back(piece);
        m_Device.flying.push_back(&piece);
        m_Device.flyingBytes += piece.size;
        if (!m_Device.hold) {
            m_Device.finish(&piece);
        }
        return 0;
    }

    UsbPiece *reap(int &fault) override
    {
        std::lock_guard<std::mutex> guard(m_Device.lock);
        fault = 0;
        if (!m_Device.landed.empty()) {
            UsbPiece *piece = m_Device.landed.front();
            m_Device.landed.pop_front();
            return piece;
        }
        if (!m_Device.gone) {
            m_Device.bell.clear();
            return nullptr;
        }
        if (m_Device.flying.empty()) {
            fault = -ENODEV;
            return nullptr;
        }
        UsbPiece *piece = m_Device.flying.front();
        m_Device.finish(piece);
        m_Device.landed.clear();
        piece->status = -ESHUTDOWN;
        piece->actual = 0;
        return piece;
    }

    void discard(UsbPiece &piece) override
    {
        std::lock_guard<std::mutex> guard(m_Device.lock);
        if (std::find(m_Device.flying.begin(), m_Device.flying.end(), &piece) == m_Device.flying.end()) {
            return;
        }
        if (!m_Device.stubborn) {
            piece.status = -ENOENT;
            piece.actual = 0;
        }
        m_Device.finish(&piece);
    }

    int configure(int value) override { return note("configure " + std::to_string(value)); }
    int setSetting(uint8_t interface, uint8_t setting) override { return note("setting " + std::to_string(interface) + ' ' + std::to_string(setting)); }
    int unstall(uint8_t endpoint) override { return note("unstall " + std::to_string(endpoint)); }
    int reset() override { return note("reset"); }
    int renew() override { return note("renew"); }

private:
    int note(const std::string &call)
    {
        std::lock_guard<std::mutex> guard(m_Device.lock);
        m_Device.calls.push_back(call);
        return 0;
    }

    FakeDevice &m_Device;
    std::string m_Busid;
    UsbShape m_Shape;
};
