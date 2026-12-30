#pragma once

#include "filecrew.h"
#include "fileparts.h"
#include "filerange.h"
#include "filespans.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QStringList>

#include <atomic>
#include <functional>
#include <memory>

struct RemotePick
{
    QString path;
    QString name;
    bool isFolder = false;
    qint64 size = 0;
    qint64 modified = 0;
};

struct BatchView
{
    enum State
    {
        Waiting,
        Running,
        Reconnecting,
        Stuck,
        Finished,
    };

    int id = 0;
    QString uuid;
    QString title;
    bool upload = false;
    bool hidden = false;
    bool counting = false;
    State state = Waiting;
    QString problem;
    qint64 total = 0;
    qint64 moved = 0;
    qint64 wire = 0;
    int files = 0;
    int ready = 0;
    int failed = 0;
    QString current;
    QString place;
    QStringList results;

    bool over() const
    {
        return state == Finished || state == Stuck;
    }
};

class FileEngine
{
public:
    static constexpr int LANES = 6;
    static constexpr int SMALL_AT_ONCE = 5;
    static constexpr int BIG_UPLOADS_AT_ONCE = 2;
    static constexpr int MOST_LANES = 4;
    static constexpr qint64 BIG = 16 * 1024 * 1024;
    static constexpr qint64 KEEP = 4 * 1024 * 1024;
    static constexpr qint64 CHUNK = 8 * 1024 * 1024;
    static constexpr qint64 STREAMING_LIMIT = 4 * 1024 * 1024;

    FileEngine();
    ~FileEngine();

    int download(const QString &uuid, const QList<RemotePick> &picks, const QString &folder,
                 const QString &title, bool hidden = false);
    int upload(const QString &uuid, const QStringList &paths, const QString &folder, const QString &title);
    void cancel(int id);
    void retry(int id);
    void forget(int id);
    void linkChanged(const QString &uuid);
    void setStreaming(bool streaming);
    void halt();

    QList<BatchView> look();
    bool working() const;
    QJsonObject record();
    void restore(const QJsonObject &from);

private:
    struct Task;
    struct Batch;
    using TaskPtr = std::shared_ptr<Task>;
    using BatchPtr = std::shared_ptr<Batch>;
    class SegmentSink;
    class SmallSink;

    int step(FileWire &wire, int lane);
    int pickStep(FileWire &wire, QMutexLocker<QMutex> &locker);
    void runTask(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token);
    void runSegment(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, FileSpan span);
    QString runExpand(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token);
    QString runWalk(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token);
    QString runSmall(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token);
    QString runUpload(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token);

    bool nextSegment(const TaskPtr &task, FileSpan *span);
    void finishLater(const BatchPtr &batch, const TaskPtr &task);
    void dropUpload(const QString &uuid, const TaskPtr &task);
    void adopt(const BatchPtr &batch, const TaskPtr &task);
    void blockWritten(const BatchPtr &batch, const TaskPtr &task, const std::shared_ptr<FilePart> &part,
                      qint64 at, qint64 count, const QString &problem, bool synced);
    void finishBig(const BatchPtr &batch, const TaskPtr &task);
    void settle(const BatchPtr &batch, const TaskPtr &task, const QString &problem, const QString &result);
    void trouble(const BatchPtr &batch, const QString &problem);
    void stick(const BatchPtr &batch, const QString &problem);
    void maybeFinish(const BatchPtr &batch);
    void startOver(const BatchPtr &batch, const TaskPtr &task);
    void moved(const BatchPtr &batch, qint64 count);
    void throttle(qint64 count, const FileTokenPtr &token);
    BatchPtr find(int id) const;
    QJsonObject describe(const BatchPtr &batch) const;

    mutable QMutex m_Mutex;
    QList<BatchPtr> m_Batches;
    QHash<QString, QJsonObject> m_Parts;
    QList<std::function<void(FileWire &)>> m_Chores;
    int m_NextId = 1;
    int m_BusySmall = 0;
    int m_BusyUploads = 0;
    LaneTuner m_Tuner { 2, MOST_LANES };
    QElapsedTimer m_Clock;
    qint64 m_BigBytes = 0;
    qint64 m_BigSeen = -60000;
    std::atomic_bool m_Streaming { false };
    QMutex m_Pace;
    double m_Allowance = 0;
    qint64 m_PacedAt = 0;
    std::unique_ptr<FileBlockWriter> m_Writer;
    std::unique_ptr<FileCrew> m_Crew;
};
