#include "usbrelease.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QUrl>

#ifdef HAVE_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#endif

#include <algorithm>

static constexpr int FLUSH_LIMIT_MS = 10 * 60 * 1000;
static constexpr int LOOK_MS = 50;
static constexpr int TOOL_LIMIT_MS = 8000;
static constexpr int ROUNDS = 6;
static constexpr int MOST_USERS = 3;

#ifdef HAVE_DBUS
enum class Reply
{
    Fine,
    Busy,
    Refused,
    Stopped,
};

static QString blockPath(const std::string &name)
{
    QString path = QStringLiteral("/org/freedesktop/UDisks2/block_devices/");
    for (char letter : name) {
        bool plain = (letter >= '0' && letter <= '9') || (letter >= 'a' && letter <= 'z') || (letter >= 'A' && letter <= 'Z');
        path += plain ? QString(QLatin1Char(letter)) : QString::asprintf("_%02x", static_cast<unsigned char>(letter));
    }
    return path;
}

static Reply askDisks(const std::string &name, const QString &interface, const QString &method, const UsbBell &stop)
{
    QDBusMessage message = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.UDisks2"), blockPath(name), interface, method);
    message << QVariantMap { { QStringLiteral("auth.no_user_interaction"), true } };
    QDBusPendingCall call = QDBusConnection::systemBus().asyncCall(message, FLUSH_LIMIT_MS);
    while (!call.isFinished()) {
        if (stop.wait(LOOK_MS)) {
            return Reply::Stopped;
        }
    }
    if (!call.isError()) {
        return Reply::Fine;
    }
    QString error = call.error().name();
    if (error.endsWith(QLatin1String(".NotMounted"))) {
        return Reply::Fine;
    }
    return error.endsWith(QLatin1String(".DeviceBusy")) || error.endsWith(QLatin1String(".Failed")) ? Reply::Busy : Reply::Refused;
}
#endif

static bool inside(const QString &path, const std::vector<std::string> &places)
{
    return std::any_of(places.begin(), places.end(), [&](const std::string &place) {
        QString one = QString::fromStdString(place);
        return path == one || path.startsWith(one + QLatin1Char('/'));
    });
}

QStringList UsbRelease::users(const std::vector<std::string> &places)
{
    QStringList names;
    if (places.empty()) {
        return names;
    }
    const QStringList processes = QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &process : processes) {
        if (!process.at(0).isDigit()) {
            continue;
        }
        QString folder = QStringLiteral("/proc/") + process;
        bool uses = inside(QFile::symLinkTarget(folder + QStringLiteral("/cwd")), places)
                || inside(QFile::symLinkTarget(folder + QStringLiteral("/exe")), places);
        if (!uses) {
            const QFileInfoList files = QDir(folder + QStringLiteral("/fd")).entryInfoList(QDir::Files | QDir::System | QDir::Dirs | QDir::NoDotAndDotDot);
            uses = std::any_of(files.begin(), files.end(), [&](const QFileInfo &file) {
                return inside(file.symLinkTarget(), places);
            });
        }
        if (!uses) {
            continue;
        }
        QFile file(folder + QStringLiteral("/comm"));
        QString name = file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()).trimmed() : QString();
        if (!name.isEmpty() && !names.contains(name)) {
            names << name;
        }
        if (names.size() >= MOST_USERS) {
            break;
        }
    }
    return names;
}

UsbRelease::Result UsbRelease::storage(const UsbScout &scout, const UsbFound &found, const UsbBell &stop, QStringList &names)
{
    bool refused = false;
    std::vector<std::string> places;
    for (int round = 0; round < ROUNDS; round++) {
        std::vector<UsbBlock> blocks = scout.blocks(found.port);
        bool held = false;
        places.clear();
        for (const UsbBlock &one : blocks) {
            held |= one.swap || !one.mounts.empty() || !one.holders.empty();
            places.insert(places.end(), one.mounts.begin(), one.mounts.end());
        }
        if (!held) {
            return Free;
        }

        bool busy = false;
#ifdef HAVE_DBUS
        std::reverse(blocks.begin(), blocks.end());
        for (const UsbBlock &one : blocks) {
            Reply reply = Reply::Fine;
            if (!one.mounts.empty()) {
                reply = askDisks(one.name, QStringLiteral("org.freedesktop.UDisks2.Filesystem"), QStringLiteral("Unmount"), stop);
            }
            else if (!one.holders.empty()) {
                reply = askDisks(one.name, QStringLiteral("org.freedesktop.UDisks2.Encrypted"), QStringLiteral("Lock"), stop);
            }
            if (reply == Reply::Stopped) {
                return Stopped;
            }
            busy |= reply == Reply::Busy;
            refused |= reply == Reply::Refused;
        }
#else
        refused = true;
#endif
        if (busy) {
            names = users(places);
            return Busy;
        }
        if (stop.wait(LOOK_MS)) {
            return Stopped;
        }
    }
    names = users(places);
    return refused && names.isEmpty() ? Locked : Busy;
}

static QByteArray runTool(const QStringList &arguments)
{
    QProcess tool;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    tool.setProcessEnvironment(environment);
    tool.setProcessChannelMode(QProcess::SeparateChannels);
    tool.start(QStringLiteral("gio"), arguments, QIODevice::ReadOnly);
    if (!tool.waitForFinished(TOOL_LIMIT_MS)) {
        tool.kill();
        tool.waitForFinished(1000);
        return QByteArray();
    }
    return tool.readAllStandardOutput();
}

void UsbRelease::phone(const UsbFound &found)
{
    QString serial = QString::fromStdString(found.serial).remove(QLatin1Char('-'));
    QString place;
    if (found.node.size() >= 7) {
        place = QStringLiteral("usb:") + QString::fromStdString(found.node.substr(found.node.size() - 7)).replace(QLatin1Char('/'), QLatin1Char(','));
    }
    const QList<QByteArray> lines = runTool({ QStringLiteral("mount"), QStringLiteral("-l") }).split('\n');
    for (const QByteArray &line : lines) {
        int arrow = line.indexOf(" -> ");
        QString target = arrow < 0 ? QString() : QString::fromUtf8(line.mid(arrow + 4)).trimmed();
        if (!target.startsWith(QLatin1String("mtp://")) && !target.startsWith(QLatin1String("gphoto2://")) && !target.startsWith(QLatin1String("afc://"))) {
            continue;
        }
        QString readable = QUrl::fromPercentEncoding(target.toUtf8());
        bool mine = (!place.isEmpty() && readable.contains(place))
                || (serial.size() >= 4 && QString(readable).remove(QLatin1Char('-')).contains(serial, Qt::CaseInsensitive));
        if (mine) {
            runTool({ QStringLiteral("mount"), QStringLiteral("-u"), target });
        }
    }
}
