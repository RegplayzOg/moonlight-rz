#pragma once

#include "filespans.h"

#include <QByteArray>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QString>
#include <QThread>
#include <QWaitCondition>

#include <functional>
#include <memory>

class FilePart
{
public:
    FilePart(const QString &folder, const QString &name);
    ~FilePart();

    QString start(qint64 size);
    QString resume(const QString &partPath, qint64 size, const FileSpans &safe);
    QString write(qint64 at, const char *data, qint64 count);
    QString sync();
    QString finish(qint64 modified, QString *finalPath);
    void close();
    void discard();

    QString partPath() const
    {
        return m_File.fileName();
    }

    static QString diskProblem(const QFile &file);

private:
    QString m_Folder;
    QString m_Name;
    QFile m_File;
};

class FileBlockWriter
{
public:
    static constexpr qint64 BLOCK = 1024 * 1024;

    using Written = std::function<void(const QString &problem, bool synced)>;

    explicit FileBlockWriter(int blocks);
    ~FileBlockWriter();

    char *acquire(const std::function<bool()> &unwanted);
    void release(char *block);
    void submit(const std::shared_ptr<FilePart> &part, qint64 at, char *block, qint64 count, Written written);
    void after(std::function<void()> work);

private:
    struct Job
    {
        std::shared_ptr<FilePart> part;
        qint64 at = 0;
        char *block = nullptr;
        qint64 count = 0;
        Written written;
        std::function<void()> work;
    };

    void run();

    int m_Blocks;
    int m_Made = 0;
    QMutex m_Mutex;
    QWaitCondition m_Work;
    QWaitCondition m_Free;
    QList<char *> m_Spare;
    QList<Job> m_Jobs;
    bool m_Stop = false;
    QThread *m_Thread;
};
