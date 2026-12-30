#pragma once

#include <QString>

namespace FileWords {

QString size(qint64 bytes);
QString speed(double bytesPerSecond);
QString timeLeft(qint64 seconds);
QString date(qint64 modified);
QString clock(qint64 milliseconds, bool hours = false);
QString problemTitle(const QString &code);
QString problemText(const QString &code, const QString &pcName);
QString nameProblem(const QString &code);
bool canRetry(const QString &code);
bool isNetwork(const QString &code);

}
