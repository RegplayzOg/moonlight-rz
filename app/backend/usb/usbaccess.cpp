#include "usbaccess.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>

static const QString PROGRAM = QStringLiteral("pkexec");
static constexpr int DISMISSED = 126;
static constexpr int NO_AGENT = 127;

static const char SCRIPT[] =
    "set -eu\n"
    "PATH=/usr/sbin:/usr/bin:/sbin:/bin\n"
    "umask 022\n"
    "case \"$1\" in 70-rzgc-usb.rules|70-rzgc-usb-[0-9a-f][0-9a-f][0-9a-f][0-9a-f]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f].rules) ;; *) exit 2 ;; esac\n"
    "mkdir -p /etc/udev/rules.d\n"
    "rm -f \"/etc/udev/rules.d/$1\"\n"
    "printf '%s' \"$2\" > \"/etc/udev/rules.d/$1\"\n"
    "udevadm control --reload\n"
    "udevadm trigger --action=change --subsystem-match=usb --property-match=DEVTYPE=usb_device\n"
    "udevadm settle --timeout=5 || true\n";

UsbAccess *UsbAccess::get()
{
    static UsbAccess *access = new UsbAccess(QCoreApplication::instance());
    return access;
}

UsbAccess::UsbAccess(QObject *parent)
    : QObject(parent)
{
    m_Tool.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(&m_Tool, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (status == QProcess::NormalExit && code == 0) {
            finish({});
            emit allowed();
        }
        else if (code == DISMISSED) {
            finish(tr("Nothing was changed."));
        }
        else if (code == NO_AGENT) {
            finish(tr("Your laptop could not ask for the password. Run the rzgc installer once more, it sets this up too."));
        }
        else {
            finish(tr("The laptop did not accept the change. Run the rzgc installer once more, it sets this up too."));
        }
    });
    connect(&m_Tool, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(tr("Your laptop cannot ask for the password here. Run the rzgc installer once more, it sets this up too."));
        }
    });
}

UsbAccess::~UsbAccess()
{
    m_Tool.disconnect(this);
}

bool UsbAccess::asking() const
{
    return m_Tool.state() != QProcess::NotRunning;
}

QString UsbAccess::ruleName()
{
    return QStringLiteral("70-rzgc-usb.rules");
}

QString UsbAccess::rule()
{
    QFile file(QStringLiteral(":/usb/70-rzgc-usb.rules"));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

static bool goodNumber(const QString &text)
{
    static const QRegularExpression four(QStringLiteral("\\A[0-9a-f]{4}\\z"));
    return four.match(text).hasMatch();
}

QString UsbAccess::oneRuleName(const QString &vendor, const QString &product)
{
    return goodNumber(vendor) && goodNumber(product) ? QStringLiteral("70-rzgc-usb-%1-%2.rules").arg(vendor, product) : QString();
}

QString UsbAccess::oneRule(const QString &vendor, const QString &product)
{
    return QStringLiteral("ACTION!=\"remove\", SUBSYSTEM==\"usb\", ENV{DEVTYPE}==\"usb_device\", ATTR{idVendor}==\"%1\", ATTR{idProduct}==\"%2\", TAG+=\"uaccess\"\n")
            .arg(vendor, product);
}

QStringList UsbAccess::command(const QString &name, const QString &text)
{
    return { QStringLiteral("/bin/sh"), QStringLiteral("-c"), QString::fromLatin1(SCRIPT), QStringLiteral("rzgc-usb"), name, text };
}

void UsbAccess::allow()
{
    run(ruleName(), rule());
}

void UsbAccess::allowOne(const QString &vendor, const QString &product)
{
    run(oneRuleName(vendor, product), oneRule(vendor, product));
}

void UsbAccess::run(const QString &name, const QString &text)
{
    if (asking() || name.isEmpty() || text.isEmpty()) {
        return;
    }
    m_Problem.clear();
    m_Tool.start(PROGRAM, command(name, text), QIODevice::NotOpen);
    emit changed();
}

void UsbAccess::finish(const QString &problem)
{
    m_Problem = problem;
    emit changed();
}
