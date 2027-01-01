#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

struct UsbEndpointShape
{
    enum Kind : uint8_t
    {
        Control = 0,
        Isochronous = 1,
        Bulk = 2,
        Interrupt = 3,
    };

    uint8_t address = 0;
    Kind kind = Control;
};

struct UsbInterfaceShape
{
    uint8_t number = 0;
    uint8_t setting = 0;
    uint8_t type = 0;
    uint8_t subType = 0;
    uint8_t protocol = 0;
    std::vector<UsbEndpointShape> endpoints;
};

struct UsbConfigShape
{
    uint8_t value = 0;
    uint8_t count = 0;
    std::vector<UsbInterfaceShape> interfaces;

    std::vector<uint8_t> numbers() const;
    const UsbEndpointShape *endpoint(uint8_t address) const;
    bool isochronous() const;
    bool storage() const;
};

struct UsbShape
{
    bool valid = false;
    uint16_t vendor = 0;
    uint16_t product = 0;
    uint16_t release = 0;
    uint8_t type = 0;
    uint8_t subType = 0;
    uint8_t protocol = 0;
    uint8_t configurations = 0;
    std::vector<UsbConfigShape> configs;

    const UsbConfigShape *config(int value) const;

    static UsbShape read(const uint8_t *from, size_t size);
};
