#pragma once

#include <QByteArray>
#include <QString>

namespace ClipText
{
    constexpr qsizetype ClientCap = 262144;
    constexpr qsizetype RawCap = ClientCap * 2;

    QString canonical(const QString& text);

    QByteArray hash(const QByteArray& utf8);
}
