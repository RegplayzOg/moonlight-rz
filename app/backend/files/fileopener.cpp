#include "fileopener.h"

#include "fileitem.h"
#include "filepaths.h"
#include "files.h"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QStandardPaths>
#include <QUuid>

FileOpener::FileOpener(QObject *parent)
    : QObject(parent)
{
}

void FileOpener::watch(FileTransfers *transfers)
{
    connect(transfers, &FileTransfers::fetched, this, &FileOpener::arrived);
    connect(transfers, &FileTransfers::fetching, this, [this](int id, double progress) {
        if (id == m_Open) {
            m_Progress = progress;
            emit changed();
        }
    });
}

QString FileOpener::folder()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/rzgc-files");
    QDir().mkpath(base);
    QFile::setPermissions(base, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return base;
}

static void removeAll(const QString &path)
{
    const QFileInfoList files = QDir(path).entryInfoList(QDir::Files | QDir::Hidden | QDir::System);
    for (const QFileInfo &file : files) {
        QFile::setPermissions(file.absoluteFilePath(), QFile::ReadOwner | QFile::WriteOwner);
    }
    QDir(path).removeRecursively();
}

void FileOpener::cleanUp()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/rzgc-files");
    if (QFileInfo(base).isSymLink()) {
        return;
    }
    QDateTime limit = QDateTime::currentDateTime().addDays(-KEEP_DAYS);
    const QFileInfoList entries = QDir(base).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const QFileInfo &entry : entries) {
        if (entry.lastModified() < limit) {
            removeAll(entry.absoluteFilePath());
        }
    }
}

bool FileOpener::isLarge(double size) const
{
    return size >= double(LARGE);
}

void FileOpener::open(const QString &uuid, const QVariantMap &item)
{
    if (!FileKind::neverStart(item.value("path").toString())) {
        request(uuid, item, true);
    }
}

void FileOpener::bring(const QString &uuid, const QVariantMap &item)
{
    request(uuid, item, false);
}

void FileOpener::request(const QString &uuid, const QVariantMap &item, bool open)
{
    if (open) {
        cancel();
    }
    RemotePick pick;
    pick.path = item.value("path").toString();
    pick.name = FilePaths::name(pick.path);
    pick.size = item.value("size").toLongLong();
    pick.modified = item.value("modified").toLongLong();
    QString key = QStringLiteral("%1|%2|%3|%4").arg(uuid, pick.path).arg(pick.size).arg(pick.modified);

    QString here = m_Here.value(key);
    if (!here.isEmpty() && QFileInfo(here).size() == pick.size && QFileInfo::exists(here)) {
        if (open) {
            launch(here, item);
        }
        else {
            emit brought(pick.path, QUrl::fromLocalFile(here));
        }
        return;
    }

    QString place = folder() + '/' + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkdir(place)) {
        emit failed(QStringLiteral("local_write"), item);
        return;
    }
    QFile::setPermissions(place, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    int id = Files::get()->transfers()->fetch(uuid, pick, place);
    m_Fetches.insert(id, { key, item, open });
    if (open) {
        m_Open = id;
        m_Name = pick.name;
        m_Progress = 0;
        emit changed();
    }
}

void FileOpener::cancel()
{
    if (m_Open == 0) {
        return;
    }
    int id = m_Open;
    m_Open = 0;
    m_Fetches.remove(id);
    Files::get()->transfers()->cancel(id);
    emit changed();
}

void FileOpener::arrived(int id, const QString &path, const QString &problem)
{
    if (!m_Fetches.contains(id)) {
        return;
    }
    Fetch fetch = m_Fetches.take(id);
    if (id == m_Open) {
        m_Open = 0;
        emit changed();
    }
    if (!problem.isEmpty() || path.isEmpty()) {
        emit failed(problem.isEmpty() ? QStringLiteral("failed") : problem, fetch.item);
        return;
    }
    QFile::setPermissions(path, QFile::ReadOwner);
    m_Here.insert(fetch.key, path);
    if (fetch.open) {
        launch(path, fetch.item);
    }
    else {
        emit brought(fetch.item.value("path").toString(), QUrl::fromLocalFile(path));
    }
}

void FileOpener::launch(const QString &path, const QVariantMap &item)
{
    if (FileKind::neverStart(path) || !QDesktopServices::openUrl(QUrl::fromLocalFile(path))) {
        emit failed(QStringLiteral("no_local_program"), item);
        return;
    }
    emit opened(FilePaths::name(item.value("path").toString()));
}
