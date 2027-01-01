#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct UsbBlock
{
    std::string name;
    std::string number;
    std::string label;
    std::vector<std::string> mounts;
    std::vector<std::string> holders;
    bool swap = false;
};

struct UsbFound
{
    enum Kind
    {
        Storage,
        Phone,
        Other,
    };

    std::string port;
    std::string node;
    std::string vendor;
    std::string product;
    std::string serial;
    std::string maker;
    std::string model;
    std::string name;
    std::string label;
    Kind kind = Other;
    uint64_t bytes = 0;
    bool charging = false;
    bool tethering = false;
    bool live = false;
    bool allowed = false;
    std::vector<UsbBlock> blocks;
};

class UsbScout
{
public:
    explicit UsbScout(std::string root = std::string(), std::vector<std::string> needed = {});

    std::vector<UsbFound> look() const;
    std::vector<UsbBlock> blocks(const std::string &port) const;
    bool chunk(const std::string &port, uint32_t &bytes) const;

private:
    struct Mount
    {
        std::string number;
        std::string point;
        std::string source;
        std::string type;
    };

    struct System
    {
        std::vector<Mount> mounts;
        std::vector<std::string> swaps;
        std::vector<std::string> numbers;
        std::vector<std::string> names;
    };

    bool inspect(const std::string &port, const System &system, UsbFound &found) const;
    std::vector<UsbBlock> blocksUnder(const std::string &folder, const System &system) const;
    UsbBlock block(const std::string &folder, const std::string &name, const System &system) const;
    bool holdsSystem(const UsbBlock &block, const System &system) const;
    System system() const;
    std::string udev(const std::string &database, const std::string &field) const;

    std::string m_Root;
    std::vector<std::string> m_Needed;
};

class UsbWatch
{
public:
    UsbWatch();
    ~UsbWatch();

    UsbWatch(const UsbWatch &) = delete;
    UsbWatch &operator=(const UsbWatch &) = delete;

    int handle() const { return m_Fd; }
    bool drain();

private:
    int m_Fd;
};
