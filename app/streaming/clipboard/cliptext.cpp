#include "cliptext.h"

#include <QCryptographicHash>

QString ClipText::canonical(const QString& text)
{
    QString out;
    out.reserve(text.size());

    for (qsizetype i = 0; i < text.size(); i++) {
        QChar c = text.at(i);

        if (c.isNull()) {
            break;
        }
        else if (c == u'\r') {
            out.append(u'\n');
            if (i + 1 < text.size() && text.at(i + 1) == u'\n') {
                i++;
            }
        }
        else if (c.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate()) {
            out.append(c);
            out.append(text.at(++i));
        }
        else if (c.isSurrogate()) {
            out.append(QChar(QChar::ReplacementCharacter));
        }
        else {
            out.append(c);
        }
    }

    return out;
}

QByteArray ClipText::hash(const QByteArray& utf8)
{
    return QCryptographicHash::hash(utf8, QCryptographicHash::Sha256);
}
