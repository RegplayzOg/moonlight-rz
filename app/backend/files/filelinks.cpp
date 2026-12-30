#include "filelinks.h"

FileLinks *FileLinks::get()
{
    static FileLinks links;
    return &links;
}

void FileLinks::setIdentity(const QSslConfiguration &identity)
{
    QWriteLocker locker(&m_Lock);
    m_Identity = identity;
}

QSslConfiguration FileLinks::identity() const
{
    QReadLocker locker(&m_Lock);
    return m_Identity;
}

void FileLinks::put(const PcLink &link)
{
    {
        QWriteLocker locker(&m_Lock);
        auto known = m_Links.constFind(link.uuid);
        if (known != m_Links.constEnd() && known->sameRoute(link)
                && known->online == link.online && known->name == link.name) {
            return;
        }
        m_Links.insert(link.uuid, link);
    }
    emit changed(link.uuid);
}

void FileLinks::remove(const QString &uuid)
{
    {
        QWriteLocker locker(&m_Lock);
        if (m_Links.remove(uuid) == 0) {
            return;
        }
    }
    emit removed(uuid);
}

PcLink FileLinks::link(const QString &uuid) const
{
    QReadLocker locker(&m_Lock);
    return m_Links.value(uuid);
}
