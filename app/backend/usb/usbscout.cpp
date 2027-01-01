#include "usbscout.h"

#include "usbshape.h"
#include "usbwire.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <functional>
#include <linux/netlink.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

static constexpr size_t MOST_TEXT = 256 * 1024;
static constexpr int DEEPEST = 8;
static constexpr int NAME_BYTES = 120;
static constexpr uint64_t KILO = 1024;
static constexpr uint64_t LARGEST_CHUNK = 1024 * KILO;
static constexpr uint64_t USUAL_CHUNK = 64 * KILO;
static constexpr uint64_t PAGE = 4 * KILO;

static constexpr uint8_t CLASS_HID = 0x03;
static constexpr uint8_t CLASS_IMAGE = 0x06;
static constexpr uint8_t CLASS_STORAGE = 0x08;
static constexpr uint8_t CLASS_HUB = 0x09;
static constexpr uint8_t CLASS_VIDEO = 0x0e;
static constexpr uint8_t CLASS_BILLBOARD = 0x11;
static constexpr uint8_t CLASS_WIRELESS = 0xe0;
static constexpr uint8_t CLASS_VENDOR = 0xff;

static const char *const PHONE_MAKERS[] = {
    "04e8", "0502", "0bb4", "0fce", "1004", "109b", "12d1", "18d1", "1bbb", "1ebf", "22b8", "22d9",
    "2717", "2a45", "2a47", "2a70", "2ae5", "2d95", "2e04", "339b", "0421",
};

static const char *const FINGERPRINT_MAKERS[] = {
    "27c6", "06cb", "138a", "04f3", "1c7a", "08ff", "147e",
};

static const char *const SYSTEM_TREES[] = {
    "/usr", "/boot", "/efi", "/var", "/nix", "/gnu", "/etc", "/opt", "/root", "/srv", "/tmp", "/cdrom", "/isodevice", "/sysroot",
};

static const char *const USER_TREES[] = {
    "/run/media", "/run/mount", "/media", "/mnt", "/var/run/media",
};

static std::string readText(const std::string &path, size_t most = MOST_TEXT)
{
    std::string text;
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        return text;
    }
    char piece[4096];
    while (text.size() < most) {
        ssize_t count = read(fd, piece, sizeof(piece));
        if (count < 0 && errno == EINTR) {
            continue;
        }
        if (count <= 0) {
            break;
        }
        text.append(piece, size_t(count));
    }
    close(fd);
    return text;
}

static std::string readLine(const std::string &path)
{
    std::string text = readText(path, 4096);
    size_t end = text.find_first_of("\r\n");
    return end == std::string::npos ? text : text.substr(0, end);
}

static std::vector<std::string> list(const std::string &folder)
{
    std::vector<std::string> names;
    DIR *dir = opendir(folder.c_str());
    if (!dir) {
        return names;
    }
    while (dirent *entry = readdir(dir)) {
        if (entry->d_name[0] != '.') {
            names.push_back(entry->d_name);
        }
    }
    closedir(dir);
    std::sort(names.begin(), names.end());
    return names;
}

static bool realFolder(const std::string &path)
{
    struct stat info;
    return lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

static bool starts(const std::string &text, const std::string &with)
{
    return text.compare(0, with.size(), with) == 0;
}

static bool within(const std::string &path, const std::string &tree)
{
    return starts(path, tree) && (path.size() == tree.size() || path[tree.size()] == '/' || tree == "/");
}

static bool has(const std::vector<std::string> &all, const std::string &one)
{
    return std::find(all.begin(), all.end(), one) != all.end();
}

template<size_t N>
static bool among(const char *const (&all)[N], const std::string &one)
{
    return std::any_of(std::begin(all), std::end(all), [&](const char *other) { return one == other; });
}

static std::vector<std::string> split(const std::string &text, char by)
{
    std::vector<std::string> parts;
    size_t at = 0;
    for (;;) {
        size_t next = text.find(by, at);
        parts.push_back(text.substr(at, next == std::string::npos ? next : next - at));
        if (next == std::string::npos) {
            return parts;
        }
        at = next + 1;
    }
}

static std::string unescape(const std::string &text)
{
    std::string all;
    for (size_t i = 0; i < text.size(); i++) {
        auto octal = [&](size_t at) { return at < text.size() && text[at] >= '0' && text[at] <= '7'; };
        if (text[i] == '\\' && octal(i + 1) && octal(i + 2) && octal(i + 3)) {
            all += char((text[i + 1] - '0') * 64 + (text[i + 2] - '0') * 8 + (text[i + 3] - '0'));
            i += 3;
        }
        else if (text[i] == '\\' && i + 3 < text.size() && text[i + 1] == 'x') {
            all += char(strtol(text.substr(i + 2, 2).c_str(), nullptr, 16));
            i += 3;
        }
        else {
            all += text[i];
        }
    }
    return all;
}

static std::string cleaned(const std::string &text)
{
    std::string all;
    for (unsigned char letter : text) {
        bool gap = letter <= ' ' || letter == 0x7f;
        if (!gap) {
            all += char(letter);
        }
        else if (!all.empty() && all.back() != ' ') {
            all += ' ';
        }
    }
    while (!all.empty() && all.back() == ' ') {
        all.pop_back();
    }
    if (all.size() > size_t(NAME_BYTES)) {
        size_t end = size_t(NAME_BYTES);
        while (end > 0 && (static_cast<unsigned char>(all[end]) & 0xc0) == 0x80) {
            end--;
        }
        all.resize(end);
    }
    return all;
}

static std::string lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](char letter) {
        return letter >= 'A' && letter <= 'Z' ? char(letter + 32) : letter;
    });
    return text;
}

static void walk(const std::string &folder, int depth, const std::function<bool(const std::string &, const std::string &)> &visit)
{
    if (depth <= 0) {
        return;
    }
    for (const std::string &name : list(folder)) {
        std::string path = folder + '/' + name;
        if (realFolder(path) && !UsbWire::goodBusid(name) && visit(path, name)) {
            walk(path, depth - 1, visit);
        }
    }
}

UsbScout::UsbScout(std::string root, std::vector<std::string> needed)
    : m_Root(std::move(root))
    , m_Needed(std::move(needed))
{
}

static bool systemPoint(const std::string &point)
{
    for (const char *tree : USER_TREES) {
        if (within(point, tree)) {
            return false;
        }
    }
    if (point == "/" || within(point, "/run")) {
        return true;
    }
    if (within(point, "/home")) {
        return std::count(point.begin(), point.end(), '/') <= 2;
    }
    return std::any_of(std::begin(SYSTEM_TREES), std::end(SYSTEM_TREES), [&](const char *tree) { return within(point, tree); });
}

UsbScout::System UsbScout::system() const
{
    System all;
    for (const std::string &line : split(readText(m_Root + "/proc/self/mountinfo", 4 * MOST_TEXT), '\n')) {
        std::vector<std::string> parts = split(line, ' ');
        size_t dash = size_t(std::find(parts.begin(), parts.end(), "-") - parts.begin());
        if (parts.size() < 6 || dash + 2 >= parts.size()) {
            continue;
        }
        Mount mount;
        mount.number = parts[2];
        mount.point = unescape(parts[4]);
        mount.type = parts[dash + 1];
        mount.source = unescape(parts[dash + 2]);
        all.mounts.push_back(mount);
    }

    std::vector<std::string> needed = m_Needed;
    for (const std::string &line : split(readText(m_Root + "/proc/swaps"), '\n')) {
        std::string path = unescape(line.substr(0, line.find_first_of(" \t")));
        if (starts(path, "/dev/")) {
            all.swaps.push_back(path.substr(5));
        }
        else if (starts(path, "/")) {
            needed.push_back(path);
        }
    }

    std::vector<const Mount *> system;
    for (const Mount &mount : all.mounts) {
        if (systemPoint(mount.point)) {
            system.push_back(&mount);
        }
    }
    for (const std::string &path : needed) {
        const Mount *best = nullptr;
        for (const Mount &mount : all.mounts) {
            if (within(path, mount.point) && (!best || mount.point.size() >= best->point.size())) {
                best = &mount;
            }
        }
        if (best) {
            system.push_back(best);
        }
    }

    for (const Mount *mount : system) {
        all.numbers.push_back(mount->number);
        if (starts(mount->source, "/dev/")) {
            all.names.push_back(mount->source.substr(5));
        }
    }
    std::string pools = m_Root + "/sys/fs/btrfs";
    for (const std::string &pool : list(pools)) {
        std::vector<std::string> members = list(pools + '/' + pool + "/devices");
        if (std::any_of(members.begin(), members.end(), [&](const std::string &one) { return has(all.names, one); })) {
            all.names.insert(all.names.end(), members.begin(), members.end());
        }
    }
    return all;
}

std::string UsbScout::udev(const std::string &database, const std::string &field) const
{
    std::string start = "E:" + field + '=';
    for (const std::string &line : split(readText(m_Root + "/run/udev/data/" + database), '\n')) {
        if (starts(line, start)) {
            return unescape(line.substr(start.size()));
        }
    }
    return std::string();
}

UsbBlock UsbScout::block(const std::string &folder, const std::string &name, const System &system) const
{
    UsbBlock one;
    one.name = name;
    one.number = readLine(folder + "/dev");
    if (!one.number.empty()) {
        one.label = cleaned(udev('b' + one.number, "ID_FS_LABEL_ENC"));
    }
    one.holders = list(folder + "/holders");
    std::string mapped = readLine(folder + "/dm/name");
    for (const Mount &mount : system.mounts) {
        bool mine = (!one.number.empty() && mount.number == one.number) || mount.source == "/dev/" + name
                || (!mapped.empty() && mount.source == "/dev/mapper/" + mapped);
        if (mine && !has(one.mounts, mount.point)) {
            one.mounts.push_back(mount.point);
        }
    }
    one.swap = has(system.swaps, name) || (!mapped.empty() && has(system.swaps, "mapper/" + mapped));
    return one;
}

std::vector<UsbBlock> UsbScout::blocksUnder(const std::string &folder, const System &system) const
{
    std::vector<UsbBlock> all;
    std::function<void(const std::string &, const std::string &, int)> add = [&](const std::string &path, const std::string &name, int depth) {
        if (depth > DEEPEST || std::any_of(all.begin(), all.end(), [&](const UsbBlock &one) { return one.name == name; })) {
            return;
        }
        all.push_back(block(path, name, system));
        std::vector<std::string> holders = all.back().holders;
        for (const std::string &holder : holders) {
            add(m_Root + "/sys/class/block/" + holder, holder, depth + 1);
        }
        for (const std::string &part : list(path)) {
            if (realFolder(path + '/' + part) && access((path + '/' + part + "/partition").c_str(), F_OK) == 0) {
                add(path + '/' + part, part, depth + 1);
            }
        }
    };
    walk(folder, DEEPEST, [&](const std::string &path, const std::string &name) {
        if (name != "block") {
            return true;
        }
        for (const std::string &disk : list(path)) {
            add(path + '/' + disk, disk, 0);
        }
        return false;
    });
    return all;
}

std::vector<UsbBlock> UsbScout::blocks(const std::string &port) const
{
    return blocksUnder(m_Root + "/sys/bus/usb/devices/" + port + '/', system());
}

bool UsbScout::chunk(const std::string &port, uint32_t &bytes) const
{
    size_t disks = 0;
    bool missing = false;
    uint64_t smallest = LARGEST_CHUNK;
    walk(m_Root + "/sys/bus/usb/devices/" + port, DEEPEST, [&](const std::string &path, const std::string &name) {
        if (name != "block") {
            return true;
        }
        for (const std::string &disk : list(path)) {
            std::string text = readLine(path + '/' + disk + "/queue/max_hw_sectors_kb");
            bool number = text.find_first_not_of("0123456789") == std::string::npos;
            disks++;
            missing |= text.empty();
            smallest = std::min<uint64_t>(smallest, number ? std::min<uint64_t>(strtoull(text.c_str(), nullptr, 10), LARGEST_CHUNK) * KILO : 0);
        }
        return false;
    });
    if (disks == 0 || missing) {
        return false;
    }
    bytes = smallest > USUAL_CHUNK && smallest % PAGE == 0 ? uint32_t(smallest) : 0;
    return true;
}

bool UsbScout::holdsSystem(const UsbBlock &block, const System &system) const
{
    if (block.swap || (!block.number.empty() && has(system.numbers, block.number)) || has(system.names, block.name)) {
        return true;
    }
    std::string mapped = readLine(m_Root + "/sys/class/block/" + block.name + "/dm/name");
    return !mapped.empty() && has(system.names, "mapper/" + mapped);
}

static bool genericMaker(const std::string &maker)
{
    std::string low = lowered(maker);
    return low.empty() || low == "generic" || low == "usb" || low == "general" || low == "android" || low == "unknown"
            || low == "manufacturer" || low == "vendorco" || low == "disk" || low == "udisk" || starts(low, "linux ") || starts(low, "usb2.0");
}

static bool genericModel(const std::string &model)
{
    std::string low = lowered(model);
    return low.empty() || low == "mass storage" || low == "mass storage device" || low == "usb device" || low == "productcode"
            || low == "usb disk" || low == "usb mass storage device" || low == "usb storage" || low == "android" || low == "udisk"
            || low == "storage device" || low == "unknown";
}

static std::string shortMaker(const std::string &maker)
{
    std::string text = maker.substr(0, maker.find(','));
    static const char *const tails[] = { " Inc.", " Inc", " Corp.", " Corp", " Corporation", " Ltd.", " Ltd", " Co.", " Technology", " Electronics" };
    for (const char *tail : tails) {
        size_t size = strlen(tail);
        if (text.size() > size && text.compare(text.size() - size, size, tail) == 0) {
            return text.substr(0, text.size() - size);
        }
    }
    return text;
}

static std::string friendlyName(const UsbFound &found)
{
    std::string maker = genericMaker(found.maker) ? std::string() : shortMaker(found.maker);
    std::string model = genericModel(found.model) ? std::string() : found.model;
    std::string what = found.kind == UsbFound::Storage ? "USB stick" : found.kind == UsbFound::Phone ? "Phone" : "USB device";
    if (model.empty()) {
        if (maker.empty()) {
            return what;
        }
        return cleaned(maker + (found.kind == UsbFound::Storage ? " USB stick" : found.kind == UsbFound::Phone ? " phone" : " USB device"));
    }
    std::string lowMaker = lowered(maker);
    std::string lowModel = lowered(model);
    std::string firstWord = lowMaker.substr(0, lowMaker.find(' '));
    if (maker.empty() || starts(lowModel, firstWord)) {
        return model;
    }
    return cleaned(maker + ' ' + model);
}

bool UsbScout::inspect(const std::string &port, const System &system, UsbFound &found) const
{
    std::string folder = m_Root + "/sys/bus/usb/devices/" + port;
    std::string bytes = readText(folder + "/descriptors");
    UsbShape shape = UsbShape::read(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
    const UsbConfigShape *config = shape.config(atoi(readLine(folder + "/bConfigurationValue").c_str()));
    std::string removable = readLine(folder + "/removable");
    if (!shape.valid || !config || config->interfaces.empty() || removable == "fixed" || shape.type == CLASS_HUB || shape.type == CLASS_BILLBOARD) {
        return false;
    }

    char node[32];
    snprintf(node, sizeof(node), "/dev/bus/usb/%03d/%03d", atoi(readLine(folder + "/busnum").c_str()), atoi(readLine(folder + "/devnum").c_str()));
    found.port = port;
    found.node = m_Root + node;
    found.vendor = readLine(folder + "/idVendor");
    found.product = readLine(folder + "/idProduct");
    found.serial = cleaned(readLine(folder + "/serial"));
    found.maker = cleaned(readLine(folder + "/manufacturer"));
    found.model = cleaned(readLine(folder + "/product"));
    found.allowed = access(found.node.c_str(), R_OK | W_OK) == 0;

    bool bootInput = false;
    bool storage = false;
    bool image = false;
    bool debug = false;
    bool plain = false;
    bool gear = false;
    bool builtIn = false;
    bool only255 = true;
    for (const UsbInterfaceShape &one : config->interfaces) {
        bootInput |= one.type == CLASS_HID && one.subType == 1 && (one.protocol == 1 || one.protocol == 2);
        storage |= one.type == CLASS_STORAGE;
        image |= one.type == CLASS_IMAGE && one.subType == 1;
        debug |= one.type == CLASS_VENDOR && one.subType == 0x42;
        plain |= one.type == CLASS_VENDOR && one.subType == 0xff && one.protocol == 0;
        gear |= one.type == 0x01 || one.type == CLASS_HID || one.type == 0x07 || one.type == CLASS_VIDEO || one.type == CLASS_WIRELESS
                || one.type == 0x0b || one.type == 0x0d;
        builtIn |= one.type == CLASS_VIDEO || one.type == CLASS_WIRELESS;
        only255 &= one.type == CLASS_VENDOR;
    }

    bool namedMtp = false;
    bool mouse = false;
    bool stick = false;
    bool keys = false;
    bool network = false;
    for (const std::string &name : list(folder)) {
        if (!starts(name, port + ':')) {
            continue;
        }
        std::string part = folder + '/' + name;
        namedMtp |= readLine(part + "/interface").find("MTP") != std::string::npos;
        for (const std::string &net : list(part + "/net")) {
            std::string state = readLine(part + "/net/" + net + "/operstate");
            network |= state == "up" || (state == "unknown" && readLine(part + "/net/" + net + "/carrier") == "1");
        }
        if (bootInput || storage) {
            continue;
        }
        walk(part, DEEPEST, [&](const std::string &path, const std::string &inner) {
            auto numbered = [&](const char *start) {
                size_t size = strlen(start);
                return inner.size() > size && starts(inner, start) && inner.find_first_not_of("0123456789", size) == std::string::npos;
            };
            mouse |= numbered("mouse");
            stick |= numbered("js");
            if (numbered("input")) {
                unsigned long long events = strtoull(readLine(path + "/capabilities/ev").c_str(), nullptr, 16);
                keys |= (events & 0x100000) != 0;
            }
            return true;
        });
    }

    bool phoneMaker = among(PHONE_MAKERS, found.vendor);
    bool apple = found.vendor == "05ac" && starts(found.product, "12") && !storage;
    std::string number = readLine(folder + "/dev");
    bool player = !number.empty() && udev('c' + number, "ID_MTP_DEVICE") == "1";
    bool reachable = image || namedMtp || player || apple;
    bool phone = reachable || debug || (phoneMaker && plain) || (phoneMaker && !gear && !storage);

    if (phone) {
        found.kind = UsbFound::Phone;
        found.charging = !reachable && !(phoneMaker && plain);
        found.tethering = network;
    }
    else if (bootInput) {
        return false;
    }
    else if (storage) {
        found.kind = UsbFound::Storage;
    }
    else {
        bool input = !stick && (mouse || keys);
        bool sensor = only255 && among(FINGERPRINT_MAKERS, found.vendor);
        if (input || network || (removable != "removable" && (builtIn || sensor))) {
            return false;
        }
        found.kind = UsbFound::Other;
        found.live = config->isochronous();
    }

    if (storage) {
        found.blocks = blocksUnder(folder, system);
        for (const UsbBlock &one : found.blocks) {
            if (holdsSystem(one, system)) {
                return false;
            }
            if (found.label.empty()) {
                found.label = one.label;
            }
            std::string size = m_Root + "/sys/class/block/" + one.name;
            if (access((size + "/partition").c_str(), F_OK) != 0 && access((size + "/dm").c_str(), F_OK) != 0) {
                found.bytes += strtoull(readLine(size + "/size").c_str(), nullptr, 10) * 512;
            }
        }
    }
    found.name = friendlyName(found);
    return true;
}

std::vector<UsbFound> UsbScout::look() const
{
    std::vector<UsbFound> all;
    System here = system();
    for (const std::string &name : list(m_Root + "/sys/bus/usb/devices")) {
        UsbFound found;
        if (UsbWire::goodBusid(name) && inspect(name, here, found)) {
            all.push_back(std::move(found));
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const UsbFound &one, const UsbFound &other) {
        return one.kind < other.kind;
    });
    return all;
}

UsbWatch::UsbWatch()
    : m_Fd(socket(AF_NETLINK, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_KOBJECT_UEVENT))
{
    sockaddr_nl address = {};
    address.nl_family = AF_NETLINK;
    address.nl_groups = 1 | 2;
    if (m_Fd >= 0 && bind(m_Fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0) {
        close(m_Fd);
        m_Fd = -1;
    }
}

UsbWatch::~UsbWatch()
{
    if (m_Fd >= 0) {
        close(m_Fd);
    }
}

bool UsbWatch::drain()
{
    bool interesting = false;
    char message[8192];
    for (int i = 0; i < 512 && m_Fd >= 0; i++) {
        ssize_t count = recv(m_Fd, message, sizeof(message), 0);
        if (count < 0) {
            if (errno == ENOBUFS) {
                interesting = true;
                continue;
            }
            break;
        }
        std::string text(message, size_t(count));
        interesting |= text.find("SUBSYSTEM=usb") != std::string::npos || text.find("SUBSYSTEM=block") != std::string::npos;
    }
    return interesting;
}
