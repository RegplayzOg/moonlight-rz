#include "usbwire.h"

#include <algorithm>
#include <cstring>

namespace UsbWire {

uint16_t read16(const uint8_t *from)
{
    return uint16_t(from[0] << 8 | from[1]);
}

uint32_t read32(const uint8_t *from)
{
    return uint32_t(from[0]) << 24 | uint32_t(from[1]) << 16 | uint32_t(from[2]) << 8 | uint32_t(from[3]);
}

void write16(uint8_t *to, uint16_t value)
{
    to[0] = uint8_t(value >> 8);
    to[1] = uint8_t(value);
}

void write32(uint8_t *to, uint32_t value)
{
    to[0] = uint8_t(value >> 24);
    to[1] = uint8_t(value >> 16);
    to[2] = uint8_t(value >> 8);
    to[3] = uint8_t(value);
}

static bool digit(char letter)
{
    return letter >= '0' && letter <= '9';
}

bool goodBusid(const std::string &busid)
{
    if (busid.empty() || busid.size() >= BUSID_SIZE) {
        return false;
    }
    size_t at = 0;
    auto number = [&]() {
        size_t from = at;
        while (at < busid.size() && digit(busid[at])) {
            at++;
        }
        return at > from;
    };
    if (!number() || at >= busid.size() || busid[at++] != '-' || !number()) {
        return false;
    }
    while (at < busid.size()) {
        if (busid[at++] != '.' || !number()) {
            return false;
        }
    }
    return true;
}

bool readAsk(const uint8_t *from, Ask &ask)
{
    ask.version = read16(from);
    ask.code = read16(from + 2);
    const char *text = reinterpret_cast<const char *>(from + 8);
    size_t size = strnlen(text, BUSID_SIZE);
    if (ask.version != VERSION || ask.code != ASK_IMPORT || size == BUSID_SIZE) {
        return false;
    }
    ask.busid.assign(text, size);
    return goodBusid(ask.busid);
}

bool readCommand(const uint8_t *from, Command &command)
{
    uint32_t kind = read32(from);
    command.number = read32(from + 4);
    uint32_t direction = read32(from + 12);
    uint32_t endpoint = read32(from + 16);
    if (kind == Unlink) {
        command.kind = Unlink;
        command.target = read32(from + 20);
        return true;
    }
    if (kind != Submit || direction > 1 || endpoint > 15) {
        return false;
    }

    command.kind = Submit;
    command.in = direction == 1;
    command.endpoint = uint8_t(endpoint);
    command.flags = read32(from + 20);
    command.length = read32(from + 24);
    command.startFrame = int32_t(read32(from + 28));
    command.packets = read32(from + 32);
    memcpy(command.setup, from + 40, sizeof(command.setup));
    if (command.packets == 0xffffffff) {
        command.packets = 0;
    }
    return command.length <= MOST_BYTES && command.packets <= MOST_PACKETS;
}

static void writeText(uint8_t *to, size_t room, const std::string &text)
{
    memcpy(to, text.data(), std::min(text.size(), room - 1));
}

void writeImport(uint8_t *to, uint32_t status, const Identity &identity)
{
    memset(to, 0, TELL_SIZE);
    write16(to, VERSION);
    write16(to + 2, TELL_IMPORT);
    write32(to + 4, status);
    uint8_t *at = to + 8;
    writeText(at, PATH_SIZE, identity.path);
    at += PATH_SIZE;
    writeText(at, BUSID_SIZE, identity.busid);
    at += BUSID_SIZE;
    write32(at, identity.bus);
    write32(at + 4, identity.device);
    write32(at + 8, identity.speed);
    write16(at + 12, identity.vendor);
    write16(at + 14, identity.product);
    write16(at + 16, identity.release);
    at[18] = identity.deviceClass;
    at[19] = identity.deviceSubClass;
    at[20] = identity.deviceProtocol;
    at[21] = identity.configuration;
    at[22] = identity.configurations;
    at[23] = identity.interfaces;
}

void writeSubmitAnswer(uint8_t *to, uint32_t number, int32_t status, uint32_t actual,
                       int32_t startFrame, uint32_t packets, uint32_t errors)
{
    memset(to, 0, HEAD_SIZE);
    write32(to, SubmitAnswer);
    write32(to + 4, number);
    write32(to + 20, uint32_t(status));
    write32(to + 24, actual);
    write32(to + 28, uint32_t(startFrame));
    write32(to + 32, packets);
    write32(to + 36, errors);
}

void writeUnlinkAnswer(uint8_t *to, uint32_t number, int32_t status)
{
    memset(to, 0, HEAD_SIZE);
    write32(to, UnlinkAnswer);
    write32(to + 4, number);
    write32(to + 20, uint32_t(status));
}

}
