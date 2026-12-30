#pragma once

#include <QJsonObject>
#include <QString>
#include <QVariant>

class FileMemory
{
public:
    static constexpr int MOST_RECENT = 12;
    static constexpr int MOST_PLACES = 200;

    static QVariant value(const char *name, const QVariant &otherwise);
    static void setValue(const char *name, const QVariant &value);

    static QVariantList pins(const QString &uuid);
    static bool isPinned(const QString &uuid, const QString &path);
    static void setPinned(const QString &uuid, const QString &path, bool pinned);

    static QVariantList recents(const QString &uuid);
    static void addRecent(const QString &uuid, const QString &path, qint64 size, qint64 modified);
    static void dropRecent(const QString &uuid, const QString &path);
    static void clearRecents(const QString &uuid);

    static qint64 place(const QString &uuid, const QString &path, qint64 size);
    static void setPlace(const QString &uuid, const QString &path, qint64 size, qint64 position);

    static QJsonObject transfers();
    static void setTransfers(const QJsonObject &record);
    static void forgetPc(const QString &uuid);

private:
    static QJsonObject object(const char *name);
    static void setObject(const char *name, const QJsonObject &object);
};
