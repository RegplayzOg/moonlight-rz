#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace UsbWire {

constexpr uint16_t VERSION = 0x0111;
constexpr uint16_t ASK_IMPORT = 0x8003;
constexpr uint16_t TELL_IMPORT = 0x0003;
constexpr size_t BUSID_SIZE = 32;
constexpr size_t PATH_SIZE = 256;
constexpr size_t ASK_SIZE = 8 + BUSID_SIZE;
constexpr size_t TELL_SIZE = 8 + PATH_SIZE + BUSID_SIZE + 24;
constexpr size_t HEAD_SIZE = 48;
constexpr size_t PACKET_SIZE = 16;
constexpr uint32_t MOST_PACKETS = 1024;
constexpr uint32_t MOST_BYTES = 64 * 1024 * 1024;

constexpr uint32_t SHORT_NOT_OK = 0x0001;
constexpr uint32_t ZERO_PACKET = 0x0040;

enum Kind : uint32_t
{
    Submit = 1,
    Unlink = 2,
    SubmitAnswer = 3,
    UnlinkAnswer = 4,
};

struct Ask
{
    uint16_t version = 0;
    uint16_t code = 0;
    std::string busid;
};

struct Identity
{
    std::string path;
    std::string busid;
    uint32_t bus = 0;
    uint32_t device = 0;
    uint32_t speed = 0;
    uint16_t vendor = 0;
    uint16_t product = 0;
    uint16_t release = 0;
    uint8_t deviceClass = 0;
    uint8_t deviceSubClass = 0;
    uint8_t deviceProtocol = 0;
    uint8_t configuration = 0;
    uint8_t configurations = 0;
    uint8_t interfaces = 0;
};

struct Command
{
    Kind kind = Submit;
    uint32_t number = 0;
    bool in = false;
    uint8_t endpoint = 0;
    uint32_t flags = 0;
    uint32_t length = 0;
    int32_t startFrame = 0;
    uint32_t packets = 0;
    uint8_t setup[8] = {};
    uint32_t target = 0;
};

uint16_t read16(const uint8_t *from);
uint32_t read32(const uint8_t *from);
void write16(uint8_t *to, uint16_t value);
void write32(uint8_t *to, uint32_t value);

bool goodBusid(const std::string &busid);
bool readAsk(const uint8_t *from, Ask &ask);
bool readCommand(const uint8_t *from, Command &command);
void writeImport(uint8_t *to, uint32_t status, const Identity &identity);
void writeSubmitAnswer(uint8_t *to, uint32_t number, int32_t status, uint32_t actual,
                       int32_t startFrame = 0, uint32_t packets = 0, uint32_t errors = 0);
void writeUnlinkAnswer(uint8_t *to, uint32_t number, int32_t status);

}
