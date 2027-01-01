#pragma once

#include "usbpipe.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct ssl_st;
struct ssl_ctx_st;

struct UsbRoute
{
    std::string host;
    uint16_t port = 0;
    std::string pinned;
    std::string certificate;
    std::string key;

    bool usable() const
    {
        return !host.empty() && port != 0 && !pinned.empty() && !certificate.empty() && !key.empty();
    }
};

struct UsbAnswer
{
    int status = 0;
    std::map<std::string, std::string> fields;
    std::string body;

    std::string field(const std::string &name) const
    {
        auto found = fields.find(name);
        return found == fields.end() ? std::string() : found->second;
    }
};

class UsbTls : public UsbPipe
{
public:
    enum Fault
    {
        Fine,
        Stopped,
        Unreachable,
        WrongPc,
        Dropped,
    };

    using Fields = std::vector<std::pair<std::string, std::string>>;

    explicit UsbTls(const UsbBell &stop);
    ~UsbTls() override;

    UsbTls(const UsbTls &) = delete;
    UsbTls &operator=(const UsbTls &) = delete;

    Fault ask(const UsbRoute &route, const std::string &method, const std::string &target, const Fields &fields,
              UsbAnswer &answer, int patience);

    int handle() const override { return m_Fd; }
    long take(uint8_t *to, size_t most) override;
    long give(const uint8_t *from, size_t size) override;
    bool wantsRoom() const override { return m_WantsRoom; }
    bool closedByPeer() const { return m_ClosedByPeer; }

    static std::string escape(const std::string &text);

private:
    Fault connectTo(const UsbRoute &route, int64_t until);
    Fault shake(const UsbRoute &route, int64_t until);
    Fault readAnswer(UsbAnswer &answer, int64_t until);
    Fault await(short events, int64_t until) const;
    void drop();

    const UsbBell &m_Stop;
    int m_Fd = -1;
    ssl_ctx_st *m_Context = nullptr;
    ssl_st *m_Ssl = nullptr;
    bool m_WantsRoom = false;
    bool m_ClosedByPeer = false;
    std::string m_Early;
};
