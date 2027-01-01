#include "usbshape.h"

#include <algorithm>

static constexpr size_t DEVICE_SIZE = 18;
static constexpr size_t CONFIG_SIZE = 9;
static constexpr size_t INTERFACE_SIZE = 9;
static constexpr size_t ENDPOINT_SIZE = 7;
static constexpr uint8_t DEVICE = 1;
static constexpr uint8_t CONFIG = 2;
static constexpr uint8_t INTERFACE = 4;
static constexpr uint8_t ENDPOINT = 5;
static constexpr uint8_t MASS_STORAGE = 8;

static uint16_t little16(const uint8_t *from)
{
    return uint16_t(from[0] | from[1] << 8);
}

std::vector<uint8_t> UsbConfigShape::numbers() const
{
    std::vector<uint8_t> all;
    for (const UsbInterfaceShape &one : interfaces) {
        if (std::find(all.begin(), all.end(), one.number) == all.end()) {
            all.push_back(one.number);
        }
    }
    return all;
}

const UsbEndpointShape *UsbConfigShape::endpoint(uint8_t address) const
{
    for (const UsbInterfaceShape &one : interfaces) {
        for (const UsbEndpointShape &endpoint : one.endpoints) {
            if (endpoint.address == address) {
                return &endpoint;
            }
        }
    }
    return nullptr;
}

bool UsbConfigShape::isochronous() const
{
    for (const UsbInterfaceShape &one : interfaces) {
        for (const UsbEndpointShape &endpoint : one.endpoints) {
            if (endpoint.kind == UsbEndpointShape::Isochronous) {
                return true;
            }
        }
    }
    return false;
}

bool UsbConfigShape::storage() const
{
    return !interfaces.empty() && std::all_of(interfaces.begin(), interfaces.end(), [](const UsbInterfaceShape &one) { return one.type == MASS_STORAGE; });
}

const UsbConfigShape *UsbShape::config(int value) const
{
    for (const UsbConfigShape &one : configs) {
        if (one.value == value) {
            return &one;
        }
    }
    return nullptr;
}

static UsbConfigShape readConfig(const uint8_t *from, size_t size)
{
    UsbConfigShape config;
    config.count = from[4];
    config.value = from[5];
    size_t at = from[0];
    while (at + 2 <= size) {
        size_t length = from[at];
        if (length < 2 || at + length > size) {
            break;
        }
        const uint8_t *part = from + at;
        if (part[1] == INTERFACE && length >= INTERFACE_SIZE) {
            UsbInterfaceShape one;
            one.number = part[2];
            one.setting = part[3];
            one.type = part[5];
            one.subType = part[6];
            one.protocol = part[7];
            config.interfaces.push_back(one);
        }
        else if (part[1] == ENDPOINT && length >= ENDPOINT_SIZE && !config.interfaces.empty()) {
            UsbEndpointShape endpoint;
            endpoint.address = part[2] & 0x8f;
            endpoint.kind = UsbEndpointShape::Kind(part[3] & 3);
            config.interfaces.back().endpoints.push_back(endpoint);
        }
        at += length;
    }
    return config;
}

UsbShape UsbShape::read(const uint8_t *from, size_t size)
{
    UsbShape shape;
    if (size < DEVICE_SIZE || from[0] < DEVICE_SIZE || from[1] != DEVICE) {
        return shape;
    }
    shape.valid = true;
    shape.type = from[4];
    shape.subType = from[5];
    shape.protocol = from[6];
    shape.vendor = little16(from + 8);
    shape.product = little16(from + 10);
    shape.release = little16(from + 12);
    shape.configurations = from[17];

    size_t at = from[0];
    while (at + CONFIG_SIZE <= size) {
        const uint8_t *part = from + at;
        size_t length = part[0];
        if (length < 2) {
            break;
        }
        if (part[1] != CONFIG || length < CONFIG_SIZE) {
            at += length;
            continue;
        }
        size_t total = std::min<size_t>(little16(part + 2), size - at);
        if (total < length) {
            break;
        }
        shape.configs.push_back(readConfig(part, total));
        at += total;
    }
    return shape;
}
