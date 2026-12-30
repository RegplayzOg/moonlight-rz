#include "filewords.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>

namespace FileWords {

static QString say(const char *text)
{
    return QCoreApplication::translate("Files", text);
}

static QString shortNumber(double value)
{
    return QLocale().toString(value, 'f', value < 9.95 ? 1 : 0);
}

QString size(qint64 bytes)
{
    if (bytes < 0) {
        return {};
    }
    if (bytes == 1) {
        return say(QT_TRANSLATE_NOOP("Files", "1 byte"));
    }
    if (bytes < 1024) {
        return say(QT_TRANSLATE_NOOP("Files", "%1 bytes")).arg(bytes);
    }
    static const char *units[] = { "KB", "MB", "GB", "TB", "PB" };
    double value = double(bytes) / 1024.0;
    int unit = 0;
    while (value >= 999.5 && unit < 4) {
        value /= 1024.0;
        unit++;
    }
    return (unit == 0 ? QLocale().toString(value, 'f', 0) : shortNumber(value)) + ' ' + units[unit];
}

QString speed(double bytesPerSecond)
{
    if (bytesPerSecond < 1000.0) {
        return {};
    }
    return say(QT_TRANSLATE_NOOP("Files", "%1/s")).arg(size(qint64(bytesPerSecond)));
}

QString timeLeft(qint64 seconds)
{
    if (seconds < 0) {
        return {};
    }
    if (seconds < 5) {
        return say(QT_TRANSLATE_NOOP("Files", "almost done"));
    }
    if (seconds < 60) {
        return say(QT_TRANSLATE_NOOP("Files", "%1 s left")).arg(seconds < 20 ? seconds : (seconds + 4) / 5 * 5);
    }
    qint64 minutes = (seconds + 30) / 60;
    if (minutes < 60) {
        return say(QT_TRANSLATE_NOOP("Files", "%1 min left")).arg(minutes);
    }
    qint64 hours = minutes / 60;
    minutes %= 60;
    if (hours >= 48) {
        return say(QT_TRANSLATE_NOOP("Files", "%1 days left")).arg(hours / 24);
    }
    return minutes == 0 ? say(QT_TRANSLATE_NOOP("Files", "%1 h left")).arg(hours)
                        : say(QT_TRANSLATE_NOOP("Files", "%1 h %2 min left")).arg(hours).arg(minutes);
}

QString date(qint64 modified)
{
    if (modified <= 0) {
        return {};
    }
    QDateTime then = QDateTime::fromMSecsSinceEpoch(modified);
    QDate today = QDate::currentDate();
    qint64 days = then.date().daysTo(today);
    QString time = QLocale().toString(then.time(), QLocale::ShortFormat);
    if (days == 0) {
        return say(QT_TRANSLATE_NOOP("Files", "Today, %1")).arg(time);
    }
    if (days == 1) {
        return say(QT_TRANSLATE_NOOP("Files", "Yesterday, %1")).arg(time);
    }
    return QLocale().toString(then.date(), then.date().year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
}

QString clock(qint64 milliseconds, bool hours)
{
    qint64 seconds = qMax<qint64>(0, milliseconds) / 1000;
    qint64 h = seconds / 3600;
    QChar zero('0');
    if (h > 0 || hours) {
        return QStringLiteral("%1:%2:%3").arg(h).arg(seconds / 60 % 60, 2, 10, zero).arg(seconds % 60, 2, 10, zero);
    }
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, zero);
}

QString problemTitle(const QString &code)
{
    if (code == QLatin1String("lost") || code == QLatin1String("offline")) {
        return say(QT_TRANSLATE_NOOP("Files", "Can't reach the PC"));
    }
    if (code == QLatin1String("wrong_pc") || code == QLatin1String("not_paired")) {
        return say(QT_TRANSLATE_NOOP("Files", "Pair with this PC again"));
    }
    if (code == QLatin1String("no_permission")) {
        return say(QT_TRANSLATE_NOOP("Files", "Files are turned off for this device"));
    }
    if (code == QLatin1String("no_files")) {
        return say(QT_TRANSLATE_NOOP("Files", "The PC needs an update"));
    }
    if (code == QLatin1String("no_user")) {
        return say(QT_TRANSLATE_NOOP("Files", "Nobody is signed in on the PC"));
    }
    if (code == QLatin1String("denied")) {
        return say(QT_TRANSLATE_NOOP("Files", "The PC doesn't allow this"));
    }
    if (code == QLatin1String("not_found")) {
        return say(QT_TRANSLATE_NOOP("Files", "It is not there any more"));
    }
    if (code == QLatin1String("not_ready")) {
        return say(QT_TRANSLATE_NOOP("Files", "The drive is empty"));
    }
    return say(QT_TRANSLATE_NOOP("Files", "That didn't work"));
}

QString problemText(const QString &code, const QString &pcName)
{
    struct Entry
    {
        const char *code;
        const char *text;
    };
    static const Entry entries[] = {
        { "lost", QT_TRANSLATE_NOOP("Files", "Check that %1 is on and that this computer is online.") },
        { "offline", QT_TRANSLATE_NOOP("Files", "Check that %1 is on and that this computer is online.") },
        { "wrong_pc", QT_TRANSLATE_NOOP("Files", "Another PC answered at this address. Remove %1 from the list and add it again.") },
        { "not_paired", QT_TRANSLATE_NOOP("Files", "%1 doesn't know this computer any more. Go back and pair again.") },
        { "no_permission", QT_TRANSLATE_NOOP("Files", "On %1, open rzgs, go to Devices, pick this computer and turn on \"Open and download files from this PC\". Then try again.") },
        { "no_files", QT_TRANSLATE_NOOP("Files", "Update rzgs on %1 to open its files here.") },
        { "no_user", QT_TRANSLATE_NOOP("Files", "Sign in on %1, then try again.") },
        { "denied", QT_TRANSLATE_NOOP("Files", "Windows keeps this closed. Try another folder.") },
        { "not_found", QT_TRANSLATE_NOOP("Files", "It was moved, renamed or deleted. Refresh the folder.") },
        { "bad_path", QT_TRANSLATE_NOOP("Files", "This place can't be opened. Try another folder.") },
        { "read_only", QT_TRANSLATE_NOOP("Files", "That drive is write-protected.") },
        { "in_use", QT_TRANSLATE_NOOP("Files", "A program on %1 is using it. Close it there and try again.") },
        { "exists", QT_TRANSLATE_NOOP("Files", "That name is already used here. Choose another one.") },
        { "disk_full", QT_TRANSLATE_NOOP("Files", "%1 has no room left on that drive. Free up some space first.") },
        { "not_ready", QT_TRANSLATE_NOOP("Files", "Put a disc or card in, then try again.") },
        { "bad_name", QT_TRANSLATE_NOOP("Files", "Windows can't use that name. Try a simpler one.") },
        { "cloud", QT_TRANSLATE_NOOP("Files", "This file is only online. Open it once on %1, then try again.") },
        { "inside_itself", QT_TRANSLATE_NOOP("Files", "A folder can't go inside itself. Choose another folder.") },
        { "same_place", QT_TRANSLATE_NOOP("Files", "It is already in this folder.") },
        { "no_recycle_bin", QT_TRANSLATE_NOOP("Files", "This drive has no Recycle Bin.") },
        { "no_program", QT_TRANSLATE_NOOP("Files", "%1 has no program for this kind of file.") },
        { "changed", QT_TRANSLATE_NOOP("Files", "The file on %1 changed in the meantime. Try again to get the new one.") },
        { "local_full", QT_TRANSLATE_NOOP("Files", "This computer has no room left. Free up some space and try again.") },
        { "local_write", QT_TRANSLATE_NOOP("Files", "This computer can't save to that folder. Choose another one.") },
        { "local_read", QT_TRANSLATE_NOOP("Files", "This computer can't read that file.") },
        { "no_local_program", QT_TRANSLATE_NOOP("Files", "This computer has no program for this kind of file.") },
        { "busy", QT_TRANSLATE_NOOP("Files", "%1 is busy with other files. Try again in a moment.") },
        { "too_big", QT_TRANSLATE_NOOP("Files", "This file is too big to show here. Download it instead.") },
        { "bad_picture", QT_TRANSLATE_NOOP("Files", "This picture can't be shown here.") },
    };
    for (const Entry &entry : entries) {
        if (code == QLatin1String(entry.code)) {
            QString text = say(entry.text);
            return text.contains(QLatin1String("%1")) ? text.arg(pcName) : text;
        }
    }
    return say(QT_TRANSLATE_NOOP("Files", "%1 couldn't do that. Try again.")).arg(pcName);
}

QString nameProblem(const QString &code)
{
    if (code.isEmpty()) {
        return {};
    }
    if (code == QLatin1String("empty")) {
        return say(QT_TRANSLATE_NOOP("Files", "Type a name first."));
    }
    if (code == QLatin1String("letters")) {
        return say(QT_TRANSLATE_NOOP("Files", "Names can't contain  < > : \" / \\ | ? *"));
    }
    if (code == QLatin1String("ends")) {
        return say(QT_TRANSLATE_NOOP("Files", "Names can't start with a space or end with a space or a dot."));
    }
    if (code == QLatin1String("long")) {
        return say(QT_TRANSLATE_NOOP("Files", "That name is too long."));
    }
    return say(QT_TRANSLATE_NOOP("Files", "Windows keeps that name for itself. Choose another one."));
}

bool isNetwork(const QString &code)
{
    return code == QLatin1String("lost") || code == QLatin1String("offline");
}

bool canRetry(const QString &code)
{
    return code != QLatin1String("no_files") && code != QLatin1String("not_paired")
            && code != QLatin1String("wrong_pc") && code != QLatin1String("cancelled");
}

}
