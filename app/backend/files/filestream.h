#pragma once

#include "filecrew.h"
#include "filerange.h"
#include "filespans.h"

#include <QElapsedTimer>
#include <QHash>
#include <QIODevice>

#include <atomic>
#include <memory>

class FileStream
{
public:
    static constexpr int LANES = 4;
    static constexpr qint64 BLOCK = 256 * 1024;
    static constexpr qint64 AHEAD = 24 * 1024 * 1024;
    static constexpr qint64 MOST_KEPT = 48 * 1024 * 1024;
    static constexpr int GIVE_UP_MS = 25000;

    FileStream(const QString &uuid, const QString &path, qint64 size);
    ~FileStream();

    qint64 read(qint64 at, char *target, qint64 most);
    qint64 size();
    void close();

    bool closed() const
    {
        return m_Token->off();
    }

    bool waiting() const
    {
        return m_Waiting.load() > 0 && m_WaitingSince.load() + 400 < m_Clock.elapsed();
    }

    bool ready() const;
    QString problem() const;
    qint64 fetched() const;
    qint64 kept() const;

private:
    struct Block
    {
        QByteArray data;
        qint64 filled = 0;
        qint64 touched = 0;
        bool claimed = false;
    };
    using BlockPtr = std::shared_ptr<Block>;

    struct Head
    {
        qint64 at = 0;
        qint64 touched = 0;
    };

    class Sink;

    int step(FileWire &wire);
    bool plan(FileSpan *span);
    bool wanted(qint64 at) const;
    qint64 reach(int head) const;
    qint64 length(qint64 index) const;
    void moveHead(qint64 at, qint64 end);
    void trim();

    QString m_Uuid;
    QString m_Path;
    FileTokenPtr m_Token = newFileToken();
    QElapsedTimer m_Clock;

    mutable QMutex m_Mutex;
    QWaitCondition m_Arrived;
    QHash<qint64, BlockPtr> m_Blocks;
    QList<Head> m_Heads;
    QByteArray m_Etag;
    qint64 m_Size = -1;
    bool m_Opened = false;
    bool m_Opening = false;
    int m_Flying = 0;
    int m_Run = 1;
    qint64 m_Fetched = 0;
    qint64 m_NotBefore = 0;
    int m_Troubles = 0;
    qint64 m_TroubleSince = -1;
    QString m_Problem;
    LaneTuner m_Tuner { 2, LANES };
    std::atomic_int m_Waiting { 0 };
    std::atomic<qint64> m_WaitingSince { 0 };
    std::unique_ptr<FileCrew> m_Crew;
};

class FileDevice : public QIODevice
{
    Q_OBJECT

public:
    explicit FileDevice(const std::shared_ptr<FileStream> &stream, QObject *parent = nullptr);

    bool isSequential() const override
    {
        return false;
    }

    qint64 size() const override;
    bool atEnd() const override;
    qint64 bytesAvailable() const override;

protected:
    qint64 readData(char *data, qint64 most) override;
    qint64 writeData(const char *data, qint64 count) override;

private:
    std::shared_ptr<FileStream> m_Stream;
};
