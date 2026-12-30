#pragma once

#include <QHash>
#include <QObject>
#include <QReadWriteLock>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QString>

#include <atomic>
#include <memory>

struct PcLink
{
    QString uuid;
    QString name;
    QString host;
    quint16 port = 0;
    QSslCertificate certificate;
    bool online = false;

    bool usable() const
    {
        return !host.isEmpty() && port != 0 && !certificate.isNull();
    }

    bool sameRoute(const PcLink &other) const
    {
        return host == other.host && port == other.port && certificate == other.certificate;
    }
};

class FileToken
{
public:
    bool off() const
    {
        return m_Off.load(std::memory_order_acquire);
    }

    void cancel()
    {
        m_Off.store(true, std::memory_order_release);
    }

private:
    std::atomic_bool m_Off { false };
};

using FileTokenPtr = std::shared_ptr<FileToken>;

inline FileTokenPtr newFileToken()
{
    return std::make_shared<FileToken>();
}

class FileLinks : public QObject
{
    Q_OBJECT

public:
    static FileLinks *get();

    void setIdentity(const QSslConfiguration &identity);
    QSslConfiguration identity() const;

    void put(const PcLink &link);
    void remove(const QString &uuid);
    PcLink link(const QString &uuid) const;

signals:
    void changed(const QString &uuid);
    void removed(const QString &uuid);

private:
    mutable QReadWriteLock m_Lock;
    QSslConfiguration m_Identity;
    QHash<QString, PcLink> m_Links;
};
