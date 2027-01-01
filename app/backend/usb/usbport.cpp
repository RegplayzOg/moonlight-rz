#include "usbport.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <linux/usbdevice_fs.h>
#include <sys/epoll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#ifndef USBDEVFS_GET_SPEED
#define USBDEVFS_GET_SPEED _IO('U', 31)
#endif

static constexpr uint32_t KILO = 1024;
static constexpr uint32_t MEGA = 1024 * KILO;
static constexpr size_t MOST_DESCRIPTORS = 512 * KILO;
static constexpr int CONTROL_LIMIT_MS = 1000;

static_assert(sizeof(usbdevfs_urb) <= sizeof(UsbPiece::system), "room for the kernel request");

static uint32_t memoryLimit()
{
    unsigned long megabytes = 16;
    if (FILE *file = fopen("/sys/module/usbcore/parameters/usbfs_memory_mb", "re")) {
        if (fscanf(file, "%lu", &megabytes) != 1) {
            megabytes = 16;
        }
        fclose(file);
    }
    if (megabytes == 0 || megabytes > 64) {
        megabytes = 64;
    }
    return uint32_t(megabytes) * MEGA / 4 * 3;
}

UsbfsPort::UsbfsPort(int fd)
    : m_Fd(fd)
{
}

UsbfsPort::~UsbfsPort()
{
    close(m_Fd);
}

std::unique_ptr<UsbfsPort> UsbfsPort::open(const std::string &node, int &fault)
{
    int fd = ::open(node.c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        fault = -errno;
        return nullptr;
    }
    return adopt(fd, fault);
}

std::unique_ptr<UsbfsPort> UsbfsPort::adopt(int fd, int &fault)
{
    std::unique_ptr<UsbfsPort> port(new UsbfsPort(fd));
    fault = port->start();
    if (fault != 0) {
        port.reset();
    }
    return port;
}

void UsbfsPort::reconnect(const std::string &node)
{
    int fault = 0;
    if (std::unique_ptr<UsbfsPort> port = open(node, fault)) {
        port->connectDrivers();
    }
}

int UsbfsPort::order(unsigned long request, void *argument) const
{
    for (;;) {
        int result = ioctl(m_Fd, request, argument);
        if (result >= 0) {
            return result;
        }
        if (errno != EINTR) {
            return -errno;
        }
    }
}

int UsbfsPort::start()
{
    std::vector<uint8_t> all;
    uint8_t piece[4096];
    if (lseek(m_Fd, 0, SEEK_SET) != 0) {
        return -errno;
    }
    while (all.size() < MOST_DESCRIPTORS) {
        ssize_t count = read(m_Fd, piece, sizeof(piece));
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count < 0) {
            return -errno;
        }
        if (count == 0) {
            break;
        }
        all.insert(all.end(), piece, piece + count);
    }
    m_Shape = UsbShape::read(all.data(), all.size());
    if (!m_Shape.valid || m_Shape.configs.empty()) {
        return -EPROTO;
    }

    usbdevfs_connectinfo info = {};
    int result = order(USBDEVFS_CONNECTINFO, &info);
    if (result < 0) {
        return result;
    }
    m_Bus = 1;
    m_Device = info.devnum;
    char link[64];
    char node[256] = {};
    snprintf(link, sizeof(link), "/proc/self/fd/%d", m_Fd);
    if (readlink(link, node, sizeof(node) - 1) > 0) {
        unsigned bus = 0;
        unsigned device = 0;
        const char *tail = strstr(node, "/bus/usb/");
        if (tail && sscanf(tail, "/bus/usb/%u/%u", &bus, &device) == 2) {
            m_Bus = bus;
            m_Device = device;
        }
    }

    result = order(USBDEVFS_GET_SPEED, nullptr);
    m_Speed = result > 0 ? uint32_t(result) : info.slow ? 1 : 3;

    uint32_t skills = 0;
    if (order(USBDEVFS_GET_CAPABILITIES, &skills) < 0) {
        skills = 0;
    }
    m_Largest = skills & USBDEVFS_CAP_BULK_SCATTER_GATHER ? MEGA : skills & USBDEVFS_CAP_NO_PACKET_SIZE_LIM ? 128 * KILO : 16 * KILO;
    m_Budget = memoryLimit();
    m_Largest = std::max(16 * KILO, std::min(m_Largest, m_Budget / 4 / (16 * KILO) * (16 * KILO)));

    m_Configuration = activeConfiguration();
    m_Original = m_Configuration;
    return 0;
}

int UsbfsPort::activeConfiguration() const
{
    if (m_Shape.configs.size() == 1) {
        return m_Shape.configs.front().value;
    }
    uint8_t value = 0;
    usbdevfs_ctrltransfer ask = {};
    ask.bRequestType = 0x80;
    ask.bRequest = 0x08;
    ask.wLength = 1;
    ask.timeout = CONTROL_LIMIT_MS;
    ask.data = &value;
    if (order(USBDEVFS_CONTROL, &ask) == 1 && m_Shape.config(value)) {
        return value;
    }
    return m_Shape.configs.front().value;
}

uint32_t UsbfsPort::events() const
{
    return EPOLLOUT;
}

UsbWire::Identity UsbfsPort::identity() const
{
    UsbWire::Identity one;
    one.path = "/sys/bus/usb/devices/" + m_Busid;
    one.busid = m_Busid;
    one.bus = m_Bus;
    one.device = m_Device;
    one.speed = m_Speed;
    one.vendor = m_Shape.vendor;
    one.product = m_Shape.product;
    one.release = m_Shape.release;
    one.deviceClass = m_Shape.type;
    one.deviceSubClass = m_Shape.subType;
    one.deviceProtocol = m_Shape.protocol;
    one.configuration = uint8_t(m_Configuration);
    one.configurations = m_Shape.configurations;
    const UsbConfigShape *config = m_Shape.config(m_Configuration);
    one.interfaces = config ? config->count : 0;
    return one;
}

int UsbfsPort::claim(uint8_t interface)
{
    usbdevfs_disconnect_claim ask = {};
    ask.interface = interface;
    ask.flags = USBDEVFS_DISCONNECT_CLAIM_EXCEPT_DRIVER;
    strcpy(ask.driver, "usbfs");
    int result = order(USBDEVFS_DISCONNECT_CLAIM, &ask);
    if (result == -ENOTTY) {
        usbdevfs_ioctl inner = {};
        inner.ifno = interface;
        inner.ioctl_code = USBDEVFS_DISCONNECT;
        order(USBDEVFS_IOCTL, &inner);
        unsigned int number = interface;
        result = order(USBDEVFS_CLAIMINTERFACE, &number);
    }
    return result < 0 ? result : 0;
}

int UsbfsPort::take()
{
    const UsbConfigShape *config = m_Shape.config(m_Configuration);
    if (!config) {
        return -EPROTO;
    }
    for (uint8_t number : config->numbers()) {
        if (std::find(m_Claimed.begin(), m_Claimed.end(), number) != m_Claimed.end()) {
            continue;
        }
        int result = claim(number);
        if (result < 0) {
            letGo();
            connectDrivers();
            return result;
        }
        m_Claimed.push_back(number);
    }
    return 0;
}

void UsbfsPort::letGo()
{
    for (uint8_t number : m_Claimed) {
        unsigned int interface = number;
        order(USBDEVFS_RELEASEINTERFACE, &interface);
    }
    m_Claimed.clear();
}

void UsbfsPort::connectDrivers()
{
    const UsbConfigShape *config = m_Shape.config(m_Configuration);
    if (!config) {
        return;
    }
    for (uint8_t number : config->numbers()) {
        usbdevfs_ioctl inner = {};
        inner.ifno = number;
        inner.ioctl_code = USBDEVFS_CONNECT;
        order(USBDEVFS_IOCTL, &inner);
    }
}

void UsbfsPort::giveBack(bool clean)
{
    if (m_Claimed.empty()) {
        return;
    }
    letGo();
    if (clean) {
        order(USBDEVFS_RESET, nullptr);
    }
    if (m_Configuration != m_Original) {
        unsigned int value = unsigned(m_Original);
        if (order(USBDEVFS_SETCONFIGURATION, &value) >= 0) {
            m_Configuration = m_Original;
        }
    }
    connectDrivers();
}

int UsbfsPort::send(UsbPiece &piece)
{
    auto *urb = reinterpret_cast<usbdevfs_urb *>(piece.system);
    memset(urb, 0, sizeof(piece.system));
    switch (piece.kind) {
    case UsbEndpointShape::Control:
        urb->type = USBDEVFS_URB_TYPE_CONTROL;
        break;
    case UsbEndpointShape::Bulk:
        urb->type = USBDEVFS_URB_TYPE_BULK;
        break;
    case UsbEndpointShape::Interrupt:
        urb->type = USBDEVFS_URB_TYPE_INTERRUPT;
        break;
    default:
        return -EOPNOTSUPP;
    }
    urb->endpoint = piece.endpoint;
    urb->flags = (piece.strict ? USBDEVFS_URB_SHORT_NOT_OK : 0) | (piece.tail ? USBDEVFS_URB_ZERO_PACKET : 0);
    urb->buffer = piece.data;
    urb->buffer_length = int(piece.size);
    urb->usercontext = &piece;
    int result = order(USBDEVFS_SUBMITURB, urb);
    return result < 0 ? result : 0;
}

UsbPiece *UsbfsPort::reap(int &fault)
{
    usbdevfs_urb *urb = nullptr;
    int result = order(USBDEVFS_REAPURBNDELAY, &urb);
    if (result < 0 || !urb) {
        fault = result == -EAGAIN ? 0 : result;
        return nullptr;
    }
    fault = 0;
    auto *piece = static_cast<UsbPiece *>(urb->usercontext);
    piece->status = urb->status;
    piece->actual = uint32_t(std::max(0, std::min(urb->actual_length, int(piece->size))));
    return piece;
}

void UsbfsPort::discard(UsbPiece &piece)
{
    order(USBDEVFS_DISCARDURB, piece.system);
}

int UsbfsPort::configure(int value)
{
    letGo();
    unsigned int wanted = unsigned(value);
    int result = order(USBDEVFS_SETCONFIGURATION, &wanted);
    if (result >= 0) {
        m_Configuration = value;
    }
    int taken = take();
    return result < 0 ? result : taken;
}

int UsbfsPort::setSetting(uint8_t interface, uint8_t setting)
{
    usbdevfs_setinterface ask = {};
    ask.interface = interface;
    ask.altsetting = setting;
    int result = order(USBDEVFS_SETINTERFACE, &ask);
    return result < 0 ? result : 0;
}

int UsbfsPort::unstall(uint8_t endpoint)
{
    unsigned int number = endpoint;
    int result = order(USBDEVFS_CLEAR_HALT, &number);
    return result < 0 ? result : 0;
}

int UsbfsPort::reset()
{
    letGo();
    int result = order(USBDEVFS_RESET, nullptr);
    int taken = take();
    return result < 0 ? result : taken;
}

int UsbfsPort::renew()
{
    const UsbConfigShape *config = m_Shape.config(m_Configuration);
    return config && config->storage() ? reset() : configure(m_Configuration);
}
