#include "usbaccess.h"

#include <QCoreApplication>
#include <QFile>
#include <QRegularExpression>
#include <QTimer>

static const QString PROGRAM = QStringLiteral("pkexec");
static constexpr int DISMISSED = 126;
static constexpr int NOT_RUN = 127;
static constexpr int TAKES_EFFECT_MS = 4000;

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
    m_Tool.setStandardInputFile(QProcess::nullDevice());
    m_Tool.setStandardOutputFile(QProcess::nullDevice());
    connect(&m_Tool, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        QByteArray said = m_Tool.readAllStandardError().trimmed();
        if (!said.isEmpty()) {
            qWarning("USB access: %s", said.constData());
        }
        if (status != QProcess::NormalExit) {
            finish(Broken);
        }
        else if (code == NOT_RUN) {
            finish(said.contains("Not authorized") ? Refused : NoWindow);
        }
        else {
            finish(code == 0 ? Done : code == DISMISSED ? Dismissed : Broken);
        }
    });
    connect(&m_Tool, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(NoWindow);
        }
    });
}

UsbAccess::~UsbAccess()
{
    m_Tool.disconnect(this);
}

bool UsbAccess::busy() const
{
    return m_Tool.state() != QProcess::NotRunning;
}

bool UsbAccess::askingFor(const QString &name) const
{
    return busy() && m_Name == name;
}

QString UsbAccess::byHand() const
{
    return m_ByHand ? QStringLiteral("curl -fsSL https://raw.githubusercontent.com/RegplayzOg/rzgc/main/install.sh | bash -s usb") : QString();
}

void UsbAccess::keepOnly(const QSet<QString> &names)
{
    bool different = m_ByHand && !names.contains(ruleName());
    m_ByHand &= !different;
    for (auto one = m_Problems.begin(); one != m_Problems.end();) {
        if (names.contains(one.key())) {
            ++one;
        }
        else {
            one = m_Problems.erase(one);
            different = true;
        }
    }
    if (different) {
        emit changed();
    }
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
    if (busy() || name.isEmpty() || text.isEmpty()) {
        return;
    }
    m_Name = name;
    m_Problems.remove(name);
    m_Tool.start(PROGRAM, QStringList { QStringLiteral("--disable-internal-agent") } + command(name, text), QIODevice::ReadOnly);
    emit changed();
}

void UsbAccess::finish(Outcome outcome)
{
    bool general = m_Name == ruleName();
    if (outcome != Done) {
        m_Problems[m_Name] = words(outcome, general);
    }
    if (general && outcome != Dismissed) {
        m_ByHand = outcome != Done;
    }
    emit changed();
    if (outcome == Done) {
        emit allowed();
        QTimer::singleShot(TAKES_EFFECT_MS, this, [this, name = m_Name]() {
            if (!busy() && !m_Problems.contains(name)) {
                m_Problems[name] = words(StillLocked, name == ruleName());
                emit changed();
            }
        });
    }
}

QString UsbAccess::words(Outcome outcome, bool general)
{
    switch (outcome) {
    case Done:
        return {};
    case Dismissed:
        return tr("Nothing was changed.");
    case NoWindow:
        return general ? tr("Your laptop could not show a password window. Copy this command and run it in a terminal instead.")
                       : tr("This needs a password window, and your laptop could not show one. Start a polkit agent, the program that shows it, then try again.");
    case Refused:
        return general ? tr("The password was not accepted. Try again, or copy this command and run it in a terminal instead.")
                       : tr("The password was not accepted. Try again.");
    case Broken:
        return general ? tr("Your laptop did not accept the change. Copy this command and run it in a terminal to see why.")
                       : tr("Your laptop did not accept the change.");
    case StillLocked:
        return tr("The change is in place, but not used yet. Unplug the device and plug it in again.");
    }
    return {};
}
