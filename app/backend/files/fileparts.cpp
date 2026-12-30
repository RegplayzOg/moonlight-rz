#include "fileparts.h"

#include "filepaths.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QStorageInfo>

#ifdef Q_OS_WIN
#include <io.h>
#else
#include <unistd.h>
#endif

static QMutex s_Names;

FilePart::FilePart(const QString &folder, const QString &name)
    : m_Folder(folder), m_Name(name)
{
}

FilePart::~FilePart()
{
    close();
}

QString FilePart::diskProblem(const QFile &file)
{
    if (file.error() == QFileDevice::ResourceError) {
        return QStringLiteral("local_full");
    }
    QStorageInfo storage(QFileInfo(file.fileName()).absolutePath());
    if (storage.isValid() && storage.bytesAvailable() >= 0 && storage.bytesAvailable() < 4 * 1024 * 1024) {
        return QStringLiteral("local_full");
    }
    return QStringLiteral("local_write");
}

QString FilePart::start(qint64 size)
{
    if (!QDir().mkpath(m_Folder)) {
        return QStringLiteral("local_write");
    }
    QStorageInfo storage(m_Folder);
    if (storage.isValid() && storage.bytesAvailable() >= 0 && storage.bytesAvailable() < size + 16 * 1024 * 1024) {
        return QStringLiteral("local_full");
    }

    QMutexLocker locker(&s_Names);
    m_File.setFileName(QDir(m_Folder).filePath(FilePaths::freeName(m_Folder, m_Name + QStringLiteral(".part"))));
    if (!m_File.open(QIODevice::ReadWrite | QIODevice::NewOnly | QIODevice::Unbuffered)) {
        return diskProblem(m_File);
    }
    return {};
}

QString FilePart::resume(const QString &partPath, qint64 size, const FileSpans &safe)
{
    QFileInfo info(partPath);
    qint64 end = safe.spans().isEmpty() ? 0 : safe.spans().last().to;
    if (!info.isFile() || info.isSymLink() || info.size() > size || info.size() < end) {
        return QStringLiteral("changed");
    }
    m_File.setFileName(partPath);
    if (!m_File.open(QIODevice::ReadWrite | QIODevice::ExistingOnly | QIODevice::Unbuffered)) {
        return diskProblem(m_File);
    }
    return {};
}

QString FilePart::write(qint64 at, const char *data, qint64 count)
{
    if (m_File.pos() != at && !m_File.seek(at)) {
        return diskProblem(m_File);
    }
    qint64 done = 0;
    while (done < count) {
        qint64 put = m_File.write(data + done, count - done);
        if (put <= 0) {
            return diskProblem(m_File);
        }
        done += put;
    }
    return {};
}

QString FilePart::sync()
{
#ifdef Q_OS_WIN
    bool fine = _commit(m_File.handle()) == 0;
#elif defined(Q_OS_LINUX)
    bool fine = fdatasync(m_File.handle()) == 0;
#else
    bool fine = fsync(m_File.handle()) == 0;
#endif
    return fine ? QString() : diskProblem(m_File);
}

QString FilePart::finish(qint64 modified, QString *finalPath)
{
    if (m_File.isOpen()) {
        if (modified > 0) {
            m_File.setFileTime(QDateTime::fromMSecsSinceEpoch(modified), QFileDevice::FileModificationTime);
        }
        m_File.unsetError();
        m_File.close();
        if (m_File.error() != QFileDevice::NoError) {
            return diskProblem(m_File);
        }
    }

    QMutexLocker locker(&s_Names);
    for (int round = 0; round < 20; round++) {
        QString target = QDir(m_Folder).filePath(FilePaths::freeName(m_Folder, m_Name));
        if (QFile::rename(m_File.fileName(), target)) {
            *finalPath = target;
            return {};
        }
        if (!QFileInfo::exists(m_File.fileName())) {
            return QStringLiteral("local_write");
        }
        if (!QFileInfo::exists(target)) {
            QThread::msleep(150);
        }
    }
    return QStringLiteral("local_write");
}

void FilePart::close()
{
    if (m_File.isOpen()) {
        m_File.close();
    }
}

void FilePart::discard()
{
    close();
    if (!m_File.fileName().isEmpty()) {
        QFile::remove(m_File.fileName());
    }
}

FileBlockWriter::FileBlockWriter(int blocks)
    : m_Blocks(blocks)
{
    m_Thread = QThread::create([this]() {
        run();
    });
    m_Thread->setObjectName(QStringLiteral("File writer"));
    m_Thread->start();
}

FileBlockWriter::~FileBlockWriter()
{
    {
        QMutexLocker locker(&m_Mutex);
        m_Stop = true;
        m_Work.wakeAll();
        m_Free.wakeAll();
    }
    m_Thread->wait();
    delete m_Thread;
    for (char *block : m_Spare) {
        delete[] block;
    }
}

char *FileBlockWriter::acquire(const std::function<bool()> &unwanted)
{
    QMutexLocker locker(&m_Mutex);
    for (;;) {
        if (m_Stop || unwanted()) {
            return nullptr;
        }
        if (!m_Spare.isEmpty()) {
            return m_Spare.takeLast();
        }
        if (m_Made < m_Blocks) {
            m_Made++;
            return new char[BLOCK];
        }
        m_Free.wait(&m_Mutex, 50);
    }
}

void FileBlockWriter::release(char *block)
{
    QMutexLocker locker(&m_Mutex);
    m_Spare.append(block);
    m_Free.wakeOne();
}

void FileBlockWriter::submit(const std::shared_ptr<FilePart> &part, qint64 at, char *block, qint64 count, Written written)
{
    QMutexLocker locker(&m_Mutex);
    Job job;
    job.part = part;
    job.at = at;
    job.block = block;
    job.count = count;
    job.written = std::move(written);
    m_Jobs.append(std::move(job));
    m_Work.wakeOne();
}

void FileBlockWriter::after(std::function<void()> work)
{
    QMutexLocker locker(&m_Mutex);
    Job job;
    job.work = std::move(work);
    m_Jobs.append(std::move(job));
    m_Work.wakeOne();
}

void FileBlockWriter::run()
{
    static constexpr int SYNC_EVERY_MS = 10000;
    QElapsedTimer sinceSync;
    sinceSync.start();

    QMutexLocker locker(&m_Mutex);
    for (;;) {
        while (m_Jobs.isEmpty() && !m_Stop) {
            if (!m_Work.wait(&m_Mutex, 4000) && m_Jobs.isEmpty()) {
                m_Made -= int(m_Spare.size());
                for (char *block : m_Spare) {
                    delete[] block;
                }
                m_Spare.clear();
            }
        }
        if (m_Jobs.isEmpty()) {
            return;
        }

        Job job = m_Jobs.takeFirst();
        locker.unlock();
        if (job.work) {
            job.work();
            job.work = {};
        }
        else {
            QString problem = job.part->write(job.at, job.block, job.count);
            bool synced = false;
            if (problem.isEmpty() && sinceSync.elapsed() > SYNC_EVERY_MS) {
                problem = job.part->sync();
                synced = problem.isEmpty();
                sinceSync.restart();
            }
            release(job.block);
            job.written(problem, synced);
            job.written = {};
            job.part.reset();
        }
        locker.relock();
    }
}
