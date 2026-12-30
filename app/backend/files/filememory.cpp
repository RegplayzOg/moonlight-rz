#include "filememory.h"

#include "fileitem.h"
#include "filepaths.h"
#include "filethumbs.h"
#include "filewords.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>

QVariant FileMemory::value(const char *name, const QVariant &otherwise)
{
    return QSettings().value(QStringLiteral("files/") + QLatin1String(name), otherwise);
}

void FileMemory::setValue(const char *name, const QVariant &value)
{
    QSettings().setValue(QStringLiteral("files/") + QLatin1String(name), value);
}

QJsonObject FileMemory::object(const char *name)
{
    return QJsonDocument::fromJson(value(name, QByteArray()).toByteArray()).object();
}

void FileMemory::setObject(const char *name, const QJsonObject &object)
{
    if (object.isEmpty()) {
        QSettings().remove(QStringLiteral("files/") + QLatin1String(name));
    }
    else {
        setValue(name, QJsonDocument(object).toJson(QJsonDocument::Compact));
    }
}

QVariantList FileMemory::pins(const QString &uuid)
{
    QVariantList all;
    const QJsonArray paths = object("pins").value(uuid).toArray();
    for (const QJsonValue &path : paths) {
        all.append(QVariantMap {
            { "path", path.toString() },
            { "name", FilePaths::name(path.toString()) },
            { "where", FilePaths::parent(path.toString()) },
        });
    }
    return all;
}

bool FileMemory::isPinned(const QString &uuid, const QString &path)
{
    const QJsonArray paths = object("pins").value(uuid).toArray();
    for (const QJsonValue &one : paths) {
        if (FilePaths::same(one.toString(), path)) {
            return true;
        }
    }
    return false;
}

void FileMemory::setPinned(const QString &uuid, const QString &path, bool pinned)
{
    QJsonObject all = object("pins");
    QJsonArray kept;
    const QJsonArray paths = all.value(uuid).toArray();
    for (const QJsonValue &one : paths) {
        if (!FilePaths::same(one.toString(), path)) {
            kept.append(one);
        }
    }
    if (pinned) {
        kept.append(path);
    }
    all[uuid] = kept;
    setObject("pins", all);
}

QVariantList FileMemory::recents(const QString &uuid)
{
    QVariantList all;
    const QJsonArray files = object("recents").value(uuid).toArray();
    for (const QJsonValue &value : files) {
        QJsonObject one = value.toObject();
        QString path = one.value("path").toString();
        QString name = FilePaths::name(path);
        FileKind::Kind kind = FileKind::of(name);
        qint64 size = one.value("size").toInteger();
        qint64 modified = one.value("modified").toInteger();
        QString thumb;
        if (FileKind::hasThumb(name, kind)) {
            thumb = QStringLiteral("image://filethumbs/") + FilePictureId { uuid, path, size, modified }.text();
        }
        all.append(QVariantMap {
            { "path", path },
            { "name", name },
            { "where", FilePaths::parent(path) },
            { "icon", FileKind::icon(kind) },
            { "thumb", thumb },
            { "size", double(size) },
            { "modified", double(modified) },
            { "sizeText", FileWords::size(size) },
        });
    }
    return all;
}

void FileMemory::dropRecent(const QString &uuid, const QString &path)
{
    QJsonObject all = object("recents");
    QJsonArray kept;
    const QJsonArray files = all.value(uuid).toArray();
    for (const QJsonValue &one : files) {
        if (!FilePaths::same(one.toObject().value("path").toString(), path)) {
            kept.append(one);
        }
    }
    all[uuid] = kept;
    setObject("recents", all);
}

void FileMemory::addRecent(const QString &uuid, const QString &path, qint64 size, qint64 modified)
{
    dropRecent(uuid, path);
    QJsonObject all = object("recents");
    QJsonArray files = all.value(uuid).toArray();
    files.prepend(QJsonObject { { "path", path }, { "size", double(size) }, { "modified", double(modified) } });
    while (files.size() > MOST_RECENT) {
        files.removeLast();
    }
    all[uuid] = files;
    setObject("recents", all);
}

void FileMemory::clearRecents(const QString &uuid)
{
    QJsonObject all = object("recents");
    all.remove(uuid);
    setObject("recents", all);
}

static QString placeKey(const QString &uuid, const QString &path, qint64 size)
{
    QByteArray text = (uuid + '|' + path.toLower() + '|' + QString::number(size)).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha1).toHex().left(20));
}

qint64 FileMemory::place(const QString &uuid, const QString &path, qint64 size)
{
    return object("places").value(placeKey(uuid, path, size)).toArray().at(0).toInteger(0);
}

void FileMemory::setPlace(const QString &uuid, const QString &path, qint64 size, qint64 position)
{
    QJsonObject all = object("places");
    QString key = placeKey(uuid, path, size);
    if (position <= 0) {
        if (!all.contains(key)) {
            return;
        }
        all.remove(key);
    }
    else {
        all[key] = QJsonArray { double(position), double(QDateTime::currentSecsSinceEpoch()) };
    }
    while (all.size() > MOST_PLACES) {
        QString oldest;
        qint64 when = 0;
        for (auto one = all.constBegin(); one != all.constEnd(); ++one) {
            qint64 at = one.value().toArray().at(1).toInteger();
            if (oldest.isEmpty() || at < when) {
                oldest = one.key();
                when = at;
            }
        }
        all.remove(oldest);
    }
    setObject("places", all);
}

QJsonObject FileMemory::transfers()
{
    return object("transfers");
}

void FileMemory::setTransfers(const QJsonObject &record)
{
    bool empty = record.value("batches").toArray().isEmpty() && record.value("parts").toObject().isEmpty();
    setObject("transfers", empty ? QJsonObject() : record);
}

void FileMemory::forgetPc(const QString &uuid)
{
    for (const char *name : { "pins", "recents" }) {
        QJsonObject all = object(name);
        if (all.contains(uuid)) {
            all.remove(uuid);
            setObject(name, all);
        }
    }
}
