#include "fileengine.h"

#include "fileitem.h"
#include "filepaths.h"
#include "filewords.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSet>

#include <algorithm>
#include <future>

static constexpr int MOST_TROUBLES = 8;
static constexpr int MOST_DEPTH = 40;
static constexpr qint64 SAME_TIME_MS = 2000;

struct FileEngine::Task
{
    enum What
    {
        Expand,
        Small,
        Big,
        Walk,
        Send,
    };

    What what = Small;
    QString remote;
    QString local;
    QString name;
    qint64 size = 0;
    qint64 modified = 0;
    int depth = 0;
    bool checkSame = false;

    qint64 counted = 0;
    int restarts = 0;
    bool open = false;
    bool opening = false;
    bool finishing = false;
    bool stale = false;
    bool busy = false;
    int lanes = 0;
    QByteArray etag;
    qint64 stamp = 0;
    std::shared_ptr<FilePart> part;
    FileSpans received;
    FileSpans written;
    FileSpans safe;
    QList<FileSpan> flying;

    QString sendId;
    qint64 sentAt = 0;
};

struct FileEngine::Batch
{
    BatchView view;
    FileTokenPtr token = newFileToken();
    QString folder;
    QList<RemotePick> picks;
    QStringList localNames;
    QStringList sources;
    QList<TaskPtr> waiting;
    QList<TaskPtr> running;
    QList<TaskPtr> failed;
    int expanding = 0;
    int troubles = 0;
    qint64 notBefore = 0;
    bool dropped = false;
};

class FileEngine::SegmentSink : public RangeSink
{
public:
    SegmentSink(FileEngine *engine, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token, FileSpan span)
        : m_Engine(engine), m_Batch(batch), m_Task(task), m_Token(token), m_Span(span), m_At(span.from)
    {
    }

    ~SegmentSink() override
    {
        flush();
        if (m_Block) {
            m_Engine->m_Writer->release(m_Block);
        }
    }

    bool opened(const RangeTold &told) override
    {
        QMutexLocker locker(&m_Engine->m_Mutex);
        if (m_Task->open) {
            if (told.size != m_Task->size) {
                m_Problem = QStringLiteral("changed");
                return false;
            }
            m_Part = m_Task->part;
            return m_Part != nullptr;
        }
        locker.unlock();

        auto part = std::make_shared<FilePart>(m_Task->local, m_Task->name);
        m_Problem = part->start(told.size);
        if (!m_Problem.isEmpty()) {
            return false;
        }
        locker.relock();
        if (m_Batch->dropped) {
            locker.unlock();
            part->discard();
            return false;
        }
        m_Batch->view.total += told.size - m_Task->size;
        m_Task->size = told.size;
        m_Task->etag = told.etag;
        m_Task->stamp = told.modified;
        m_Task->part = part;
        m_Task->open = true;
        m_Task->opening = false;
        m_Part = part;
        locker.unlock();
        m_Engine->m_Crew->wake();
        return true;
    }

    char *room(qint64 *most) override
    {
        if (!m_Block) {
            FileTokenPtr token = m_Token;
            m_Block = m_Engine->m_Writer->acquire([token]() {
                return token->off();
            });
            m_Fill = 0;
            if (!m_Block) {
                return nullptr;
            }
        }
        *most = FileBlockWriter::BLOCK - m_Fill;
        return m_Block + m_Fill;
    }

    bool took(qint64 count) override
    {
        m_Fill += count;
        m_At += count;
        {
            QMutexLocker locker(&m_Engine->m_Mutex);
            if (m_Task->part != m_Part) {
                m_Fill = 0;
                return false;
            }
            m_Task->received.add(m_At - count, m_At);
            m_Engine->m_BigBytes += count;
            m_Engine->moved(m_Batch, count);
        }
        if (m_Fill == FileBlockWriter::BLOCK || m_At >= m_Span.to) {
            flush();
        }
        m_Engine->throttle(count, m_Token);
        return !m_Token->off();
    }

    void flush()
    {
        if (!m_Block || m_Fill == 0) {
            return;
        }
        qint64 from = m_At - m_Fill;
        qint64 count = m_Fill;
        FileEngine *engine = m_Engine;
        BatchPtr batch = m_Batch;
        TaskPtr task = m_Task;
        std::shared_ptr<FilePart> part = m_Part;
        m_Engine->m_Writer->submit(part, from, m_Block, count, [=](const QString &problem, bool synced) {
            engine->blockWritten(batch, task, part, from, count, problem, synced);
        });
        m_Block = nullptr;
        m_Fill = 0;
    }

    QString problem() const
    {
        return m_Problem;
    }

private:
    FileEngine *m_Engine;
    BatchPtr m_Batch;
    TaskPtr m_Task;
    FileTokenPtr m_Token;
    std::shared_ptr<FilePart> m_Part;
    FileSpan m_Span;
    qint64 m_At;
    char *m_Block = nullptr;
    qint64 m_Fill = 0;
    QString m_Problem;
};

class FileEngine::SmallSink : public RangeSink
{
public:
    SmallSink(FileEngine *engine, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token)
        : m_Engine(engine), m_Batch(batch), m_Task(task), m_Token(token)
    {
    }

    ~SmallSink() override
    {
        flush();
        if (m_Block) {
            m_Engine->m_Writer->release(m_Block);
        }
    }

    bool opened(const RangeTold &told) override
    {
        if (!m_Task->part) {
            auto part = std::make_shared<FilePart>(m_Task->local, m_Task->name);
            m_Problem = part->start(told.size);
            if (!m_Problem.isEmpty()) {
                return false;
            }
            QMutexLocker locker(&m_Engine->m_Mutex);
            m_Batch->view.total += told.size - m_Task->size;
            m_Task->part = part;
            m_Task->etag = told.etag;
            m_Task->stamp = told.modified;
            m_Task->size = told.size;
        }
        else if (told.size != m_Task->size) {
            m_Problem = QStringLiteral("changed");
            return false;
        }
        return true;
    }

    char *room(qint64 *most) override
    {
        if (!m_Block) {
            FileTokenPtr token = m_Token;
            m_Block = m_Engine->m_Writer->acquire([token]() {
                return token->off();
            });
            m_Fill = 0;
            if (!m_Block) {
                return nullptr;
            }
        }
        *most = FileBlockWriter::BLOCK - m_Fill;
        return m_Block + m_Fill;
    }

    bool took(qint64 count) override
    {
        m_Fill += count;
        {
            QMutexLocker locker(&m_Engine->m_Mutex);
            m_Engine->moved(m_Batch, count);
            m_Task->counted += count;
        }
        if (m_Fill == FileBlockWriter::BLOCK && !flush()) {
            return false;
        }
        m_Engine->throttle(count, m_Token);
        return !m_Token->off();
    }

    bool flush()
    {
        if (m_Fill > 0 && m_Problem.isEmpty()) {
            m_Problem = m_Task->part->write(m_Task->sentAt, m_Block, m_Fill);
            if (m_Problem.isEmpty()) {
                m_Task->sentAt += m_Fill;
            }
            m_Fill = 0;
        }
        return m_Problem.isEmpty();
    }

    QString problem() const
    {
        return m_Problem;
    }

private:
    FileEngine *m_Engine;
    BatchPtr m_Batch;
    TaskPtr m_Task;
    FileTokenPtr m_Token;
    char *m_Block = nullptr;
    qint64 m_Fill = 0;
    QString m_Problem;
};

FileEngine::FileEngine()
    : m_Writer(std::make_unique<FileBlockWriter>(12))
{
    m_Clock.start();
    m_Crew = std::make_unique<FileCrew>(QStringLiteral("File transfer"), LANES, [this](FileWire &wire, int lane) {
        return step(wire, lane);
    });
}

FileEngine::~FileEngine()
{
    halt();
}

void FileEngine::halt()
{
    {
        QMutexLocker locker(&m_Mutex);
        for (const BatchPtr &batch : m_Batches) {
            batch->token->cancel();
        }
    }
    if (m_Crew) {
        m_Crew->stop();
    }
    m_Writer.reset();

    QMutexLocker locker(&m_Mutex);
    for (const BatchPtr &batch : m_Batches) {
        for (const TaskPtr &task : batch->running + batch->waiting + batch->failed) {
            if (task->part && task->safe.total() != task->written.total() && task->part->sync().isEmpty()) {
                task->safe = task->written;
            }
        }
    }
}

FileEngine::BatchPtr FileEngine::find(int id) const
{
    for (const BatchPtr &batch : m_Batches) {
        if (batch->view.id == id) {
            return batch;
        }
    }
    return {};
}

int FileEngine::download(const QString &uuid, const QList<RemotePick> &picks, const QString &folder,
                         const QString &title, bool hidden)
{
    auto batch = std::make_shared<Batch>();
    batch->view.uuid = uuid;
    batch->view.title = title;
    batch->view.hidden = hidden;
    batch->view.place = folder;
    batch->folder = folder;
    batch->picks = picks;

    QStringList taken;
    for (const RemotePick &pick : picks) {
        QString name = FilePaths::localName(pick.name);
        if (pick.isFolder) {
            name = FilePaths::freeName(folder, name, taken);
            taken.append(name);
        }
        batch->localNames.append(name);
    }

    QMutexLocker locker(&m_Mutex);
    batch->view.id = m_NextId++;
    for (qsizetype i = 0; i < picks.size(); i++) {
        const RemotePick &pick = picks[i];
        auto task = std::make_shared<Task>();
        task->remote = pick.path;
        task->modified = pick.modified;
        if (pick.isFolder) {
            task->what = Task::Expand;
            task->local = QDir(folder).filePath(batch->localNames[i]);
            batch->expanding++;
        }
        else {
            task->what = pick.size >= BIG ? Task::Big : Task::Small;
            task->local = folder;
            task->name = batch->localNames[i];
            task->size = pick.size;
            batch->view.files++;
            batch->view.total += pick.size;
        }
        batch->waiting.append(task);
    }
    batch->view.counting = batch->expanding > 0;
    if (hidden) {
        m_Batches.prepend(batch);
    }
    else {
        m_Batches.append(batch);
    }
    int id = batch->view.id;
    locker.unlock();
    m_Crew->wake();
    return id;
}

int FileEngine::upload(const QString &uuid, const QStringList &paths, const QString &folder, const QString &title)
{
    auto batch = std::make_shared<Batch>();
    batch->view.uuid = uuid;
    batch->view.title = title;
    batch->view.upload = true;
    batch->view.place = folder;
    batch->folder = folder;
    batch->sources = paths;

    for (const QString &path : paths) {
        QFileInfo info(path);
        auto task = std::make_shared<Task>();
        task->local = info.absoluteFilePath();
        task->remote = folder;
        task->name = info.fileName();
        if (info.isDir()) {
            task->what = Task::Walk;
            batch->expanding++;
        }
        else {
            task->what = Task::Send;
            task->size = info.size();
            batch->view.files++;
            batch->view.total += task->size;
        }
        batch->waiting.append(task);
    }
    batch->view.counting = batch->expanding > 0;

    QMutexLocker locker(&m_Mutex);
    batch->view.id = m_NextId++;
    m_Batches.append(batch);
    int id = batch->view.id;
    locker.unlock();
    m_Crew->wake();
    return id;
}

void FileEngine::cancel(int id)
{
    QMutexLocker locker(&m_Mutex);
    BatchPtr batch = find(id);
    if (!batch) {
        return;
    }
    batch->token->cancel();
    batch->dropped = true;
    batch->view.state = BatchView::Finished;
    batch->view.problem = QStringLiteral("cancelled");
    m_Batches.removeOne(batch);

    QList<TaskPtr> tasks = batch->waiting + batch->running + batch->failed;
    QList<std::shared_ptr<FilePart>> parts;
    for (const TaskPtr &task : tasks) {
        if (task->busy) {
            continue;
        }
        if (!task->sendId.isEmpty()) {
            dropUpload(batch->view.uuid, task);
        }
        if (task->part) {
            m_Parts.remove(task->part->partPath());
            parts.append(task->part);
            task->part.reset();
        }
    }
    locker.unlock();
    m_Writer->after([parts]() {
        for (const auto &part : parts) {
            part->discard();
        }
    });
    m_Crew->wake();
}

void FileEngine::forget(int id)
{
    QMutexLocker locker(&m_Mutex);
    BatchPtr batch = find(id);
    if (batch && batch->view.state == BatchView::Finished) {
        m_Batches.removeOne(batch);
    }
}

void FileEngine::retry(int id)
{
    QMutexLocker locker(&m_Mutex);
    BatchPtr batch = find(id);
    if (!batch || !batch->view.over()) {
        return;
    }
    batch->token = newFileToken();
    batch->troubles = 0;
    batch->notBefore = 0;
    for (const TaskPtr &task : batch->failed) {
        task->restarts = 0;
        if (task->what == Task::Expand || task->what == Task::Walk) {
            batch->expanding++;
        }
    }
    batch->waiting = batch->failed + batch->waiting;
    batch->failed.clear();
    batch->view.failed = 0;
    batch->view.problem.clear();
    batch->view.counting = batch->expanding > 0;
    batch->view.state = BatchView::Waiting;
    locker.unlock();
    m_Crew->wake();
}

void FileEngine::linkChanged(const QString &uuid)
{
    PcLink link = FileLinks::get()->link(uuid);
    if (!link.online) {
        return;
    }
    QList<int> again;
    {
        QMutexLocker locker(&m_Mutex);
        for (const BatchPtr &batch : m_Batches) {
            if (batch->view.uuid != uuid) {
                continue;
            }
            if (batch->view.state == BatchView::Stuck && FileWords::isNetwork(batch->view.problem)) {
                again.append(batch->view.id);
            }
            else if (batch->notBefore > 0) {
                batch->notBefore = 0;
            }
        }
    }
    for (int id : again) {
        retry(id);
    }
    m_Crew->wake();
}

void FileEngine::setStreaming(bool streaming)
{
    m_Streaming = streaming;
    {
        QMutexLocker locker(&m_Pace);
        m_Allowance = 0;
        m_PacedAt = m_Clock.elapsed();
    }
    m_Crew->wake();
}

bool FileEngine::working() const
{
    QMutexLocker locker(&m_Mutex);
    for (const BatchPtr &batch : m_Batches) {
        if (!batch->view.over()) {
            return true;
        }
    }
    return false;
}

QList<BatchView> FileEngine::look()
{
    QMutexLocker locker(&m_Mutex);
    QList<BatchView> all;
    for (const BatchPtr &batch : m_Batches) {
        BatchView view = batch->view;
        view.current = batch->running.isEmpty() ? QString() : batch->running.first()->name;
        all.append(view);
    }
    return all;
}

void FileEngine::moved(const BatchPtr &batch, qint64 count)
{
    batch->view.moved += count;
    batch->view.wire += count;
    if (count > 0) {
        batch->troubles = 0;
        if (batch->view.state == BatchView::Reconnecting) {
            batch->view.state = BatchView::Running;
        }
    }
}

void FileEngine::throttle(qint64 count, const FileTokenPtr &token)
{
    if (!m_Streaming) {
        return;
    }
    qint64 pause = 0;
    {
        QMutexLocker locker(&m_Pace);
        qint64 now = m_Clock.elapsed();
        m_Allowance = qMin<double>(STREAMING_LIMIT / 4, m_Allowance + double(now - m_PacedAt) * STREAMING_LIMIT / 1000.0);
        m_PacedAt = now;
        m_Allowance -= double(count);
        if (m_Allowance < 0) {
            pause = qint64(-m_Allowance * 1000.0 / STREAMING_LIMIT);
        }
    }
    for (; pause > 0 && !token->off() && m_Streaming; pause -= 50) {
        QThread::msleep(qMin<qint64>(50, pause));
    }
}

int FileEngine::step(FileWire &wire, int)
{
    QMutexLocker locker(&m_Mutex);
    return pickStep(wire, locker);
}

bool FileEngine::nextSegment(const TaskPtr &task, FileSpan *span)
{
    if (task->finishing || task->opening || task->stale) {
        return false;
    }
    if (!task->open) {
        task->opening = true;
        *span = { 0, qMin<qint64>(task->size, 8 * 1024 * 1024) };
        return true;
    }

    if (task->written.total() >= task->size) {
        return false;
    }

    FileSpans busy = task->received;
    for (const FileSpan &flight : task->flying) {
        busy.add(flight.from, flight.to);
    }
    if (!busy.gap(0, task->size, span)) {
        return false;
    }
    qint64 left = task->size - busy.total();
    qint64 most = qMax<qint64>(2 * 1024 * 1024, qMin<qint64>(32 * 1024 * 1024, left / (2 * m_Tuner.lanes())));
    if (span->size() > most + 1024 * 1024) {
        span->to = span->from + most;
    }
    return true;
}

void FileEngine::dropUpload(const QString &uuid, const TaskPtr &task)
{
    QString folder = task->remote;
    QString id = task->sendId;
    task->sendId.clear();
    m_Chores.append([uuid, folder, id](FileWire &wire) {
        fileCall(wire, FileLinks::get()->link(uuid), newFileToken(), "POST", "upload-cancel",
                 WireQuery().add("dir", folder).add("id", id));
    });
}

int FileEngine::pickStep(FileWire &wire, QMutexLocker<QMutex> &locker)
{
    if (!m_Chores.isEmpty()) {
        std::function<void(FileWire &)> chore = m_Chores.takeFirst();
        locker.unlock();
        chore(wire);
        return 0;
    }

    qint64 now = m_Clock.elapsed();
    int again = FileCrew::SLEEP;
    int bigLanes = 0;
    int busy = m_BusySmall + m_BusyUploads;
    bool bigActive = false;
    for (const BatchPtr &batch : m_Batches) {
        for (const TaskPtr &task : batch->running) {
            if (task->what == Task::Big) {
                bigLanes += task->lanes;
                bigActive = bigActive || !task->finishing;
            }
        }
    }
    bool streaming = m_Streaming;
    int laneLimit = streaming ? 1 : m_Tuner.lanes();
    if (streaming && bigLanes + busy >= 1) {
        return 500;
    }

    const QList<BatchPtr> batches = m_Batches;
    for (const BatchPtr &batch : batches) {
        if (batch->view.over() || batch->token->off()) {
            continue;
        }
        if (batch->notBefore > now) {
            int pause = int(batch->notBefore - now) + 1;
            again = again < 0 ? pause : qMin(again, pause);
            continue;
        }

        if (bigLanes < laneLimit) {
            const QList<TaskPtr> running = batch->running;
            for (const TaskPtr &task : running) {
                if (task->what != Task::Big) {
                    continue;
                }
                if (task->open && !task->finishing && task->lanes == 0 && task->written.total() >= task->size) {
                    finishLater(batch, task);
                    continue;
                }
                FileSpan span;
                if (nextSegment(task, &span)) {
                    task->lanes++;
                    task->flying.append(span);
                    m_BigSeen = now;
                    locker.unlock();
                    runSegment(wire, batch, task, span);
                    m_Crew->wake();
                    return 0;
                }
            }
        }

        for (qsizetype i = 0; i < batch->waiting.size(); i++) {
            TaskPtr task = batch->waiting[i];
            if (task->busy) {
                again = again < 0 ? 100 : qMin(again, 100);
                continue;
            }
            if (task->what == Task::Big) {
                if (bigActive || bigLanes >= laneLimit) {
                    if (i > 200) {
                        break;
                    }
                    continue;
                }
                batch->waiting.removeAt(i);
                batch->running.append(task);
                if (batch->view.state == BatchView::Waiting) {
                    batch->view.state = BatchView::Running;
                }
                if (now - m_BigSeen > 30000) {
                    m_Tuner.restart(now, m_BigBytes);
                }
                m_BigSeen = now;
                if (!task->open) {
                    adopt(batch, task);
                }
                locker.unlock();
                m_Crew->wake();
                return 0;
            }
            if (task->what == Task::Send && task->size >= BIG) {
                if (m_BusyUploads >= BIG_UPLOADS_AT_ONCE) {
                    if (i > 200) {
                        break;
                    }
                    continue;
                }
                m_BusyUploads++;
            }
            else {
                if (m_BusySmall >= SMALL_AT_ONCE) {
                    break;
                }
                m_BusySmall++;
            }
            batch->waiting.removeAt(i);
            batch->running.append(task);
            if (batch->view.state == BatchView::Waiting) {
                batch->view.state = BatchView::Running;
            }
            bool heavy = task->what == Task::Send && task->size >= BIG;
            task->busy = true;
            FileTokenPtr token = batch->token;
            locker.unlock();
            runTask(wire, batch, task, token);
            locker.relock();
            task->busy = false;
            (heavy ? m_BusyUploads : m_BusySmall)--;
            locker.unlock();
            m_Crew->wake();
            return 0;
        }
    }

    if (bigActive) {
        int before = m_Tuner.lanes();
        m_Tuner.sample(now, m_BigBytes);
        if (m_Tuner.lanes() > before) {
            locker.unlock();
            m_Crew->wake();
            return 0;
        }
        return 100;
    }
    return again;
}

void FileEngine::adopt(const BatchPtr &batch, const TaskPtr &task)
{
    if (batch->view.hidden) {
        return;
    }
    for (auto entry = m_Parts.begin(); entry != m_Parts.end(); ++entry) {
        const QJsonObject &saved = entry.value();
        if (saved.value("uuid").toString() != batch->view.uuid || saved.value("remote").toString() != task->remote
                || saved.value("local").toString() != task->local || saved.value("size").toInteger() != task->size) {
            continue;
        }
        bool used = false;
        for (const BatchPtr &other : m_Batches) {
            for (const TaskPtr &busy : other->waiting + other->running + other->failed) {
                used = used || (busy->part && busy->part->partPath() == entry.key());
            }
        }
        if (used) {
            continue;
        }
        FileSpans safe = FileSpans::fromJson(saved.value("spans").toArray(), task->size);
        auto part = std::make_shared<FilePart>(task->local, task->name);
        if (safe.total() == 0 || !part->resume(entry.key(), task->size, safe).isEmpty()) {
            continue;
        }
        task->part = part;
        task->etag = saved.value("etag").toString().toLatin1();
        task->stamp = saved.value("stamp").toInteger();
        task->received = safe;
        task->written = safe;
        task->safe = safe;
        task->open = true;
        batch->view.moved += safe.total();
        return;
    }
}

void FileEngine::finishLater(const BatchPtr &batch, const TaskPtr &task)
{
    task->finishing = true;
    m_Writer->after([this, batch, task]() {
        finishBig(batch, task);
    });
}

void FileEngine::runSegment(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, FileSpan span)
{
    RangeAsk ask;
    ask.link = FileLinks::get()->link(batch->view.uuid);
    {
        QMutexLocker locker(&m_Mutex);
        ask.token = batch->token;
        ask.etag = task->etag;
    }
    ask.path = task->remote;
    ask.from = span.from;
    ask.to = span.to;

    QString problem;
    {
        SegmentSink sink(this, batch, task, ask.token, span);
        problem = fetchRange(wire, ask, sink);
        if (!sink.problem().isEmpty()) {
            problem = sink.problem();
        }
    }

    QMutexLocker locker(&m_Mutex);
    task->lanes--;
    if (!task->open) {
        task->opening = false;
    }
    for (qsizetype i = 0; i < task->flying.size(); i++) {
        if (task->flying[i].from == span.from && task->flying[i].to == span.to) {
            task->flying.removeAt(i);
            break;
        }
    }
    if (ask.token->off() || !batch->running.contains(task)) {
        return;
    }
    if (task->finishing) {
        return;
    }
    if (problem == QLatin1String("changed")) {
        task->stale = true;
    }
    if (task->stale) {
        if (task->lanes == 0) {
            startOver(batch, task);
        }
        return;
    }
    if (problem.isEmpty() || problem == QLatin1String("stopped")) {
        return;
    }
    if (FileWords::isNetwork(problem) || problem == QLatin1String("busy")) {
        trouble(batch, QStringLiteral("lost"));
        return;
    }
    settle(batch, task, problem, {});
}

void FileEngine::startOver(const BatchPtr &batch, const TaskPtr &task)
{
    if (task->part) {
        m_Parts.remove(task->part->partPath());
        std::shared_ptr<FilePart> old = task->part;
        m_Writer->after([old]() {
            old->discard();
        });
    }
    batch->view.moved -= task->what == Task::Big ? task->received.total() : task->counted;
    task->part.reset();
    task->etag.clear();
    task->received.clear();
    task->written.clear();
    task->safe.clear();
    task->open = false;
    task->opening = false;
    task->stale = false;
    task->counted = 0;
    task->sentAt = 0;
    task->sendId.clear();
    if (++task->restarts > 3) {
        settle(batch, task, QStringLiteral("changed"), {});
    }
}

void FileEngine::blockWritten(const BatchPtr &batch, const TaskPtr &task, const std::shared_ptr<FilePart> &part,
                              qint64 at, qint64 count, const QString &problem, bool synced)
{
    QMutexLocker locker(&m_Mutex);
    if (task->part != part) {
        return;
    }
    if (!problem.isEmpty()) {
        task->received.remove(at, at + count);
        if (!batch->token->off()) {
            settle(batch, task, problem, {});
        }
        return;
    }
    task->written.add(at, at + count);
    if (synced) {
        task->safe = task->written;
    }
    if (task->written.total() >= task->size && !task->finishing && batch->running.contains(task)) {
        task->finishing = true;
        locker.unlock();
        finishBig(batch, task);
    }
}

void FileEngine::finishBig(const BatchPtr &batch, const TaskPtr &task)
{
    std::shared_ptr<FilePart> part;
    {
        QMutexLocker locker(&m_Mutex);
        part = task->part;
        if (!part) {
            return;
        }
        m_Parts.remove(part->partPath());
    }
    QString result;
    QString problem = part->finish(task->stamp > 0 ? task->stamp : task->modified, &result);
    QMutexLocker locker(&m_Mutex);
    if (problem.isEmpty()) {
        task->part.reset();
    }
    if (batch->running.contains(task)) {
        settle(batch, task, problem, task->depth == 0 ? result : QString());
    }
    locker.unlock();
    m_Crew->wake();
}

void FileEngine::trouble(const BatchPtr &batch, const QString &problem)
{
    if (batch->notBefore > m_Clock.elapsed()) {
        return;
    }
    batch->troubles++;
    if (batch->troubles > MOST_TROUBLES) {
        stick(batch, problem);
        return;
    }
    qint64 pause = qMin<qint64>(15000, 500LL << qMin(batch->troubles - 1, 5));
    batch->notBefore = qMax(batch->notBefore, m_Clock.elapsed() + pause);
    batch->view.state = BatchView::Reconnecting;
}

void FileEngine::stick(const BatchPtr &batch, const QString &problem)
{
    batch->view.state = BatchView::Stuck;
    batch->view.problem = problem;
    batch->token->cancel();
    batch->waiting = batch->running + batch->waiting;
    batch->running.clear();
}

void FileEngine::settle(const BatchPtr &batch, const TaskPtr &task, const QString &problem, const QString &result)
{
    if (!batch->running.removeOne(task)) {
        return;
    }
    bool structural = task->what == Task::Expand || task->what == Task::Walk;
    if (structural) {
        batch->expanding--;
        batch->view.counting = batch->expanding > 0;
    }

    if (problem.isEmpty()) {
        batch->troubles = 0;
        if (!structural) {
            batch->view.ready++;
        }
        if (!result.isEmpty() && batch->view.results.size() < 200) {
            batch->view.results.append(result);
        }
    }
    else {
        bool forAll = problem == QLatin1String("local_full") || problem == QLatin1String("disk_full")
                || problem == QLatin1String("no_permission") || problem == QLatin1String("not_paired")
                || problem == QLatin1String("no_files") || problem == QLatin1String("no_user")
                || problem == QLatin1String("wrong_pc");
        if (task->part && task->what != Task::Big) {
            std::shared_ptr<FilePart> part = task->part;
            m_Writer->after([part]() {
                part->discard();
            });
            task->part.reset();
        }
        if (task->what != Task::Big) {
            batch->view.moved -= task->counted;
            task->counted = 0;
            task->sentAt = 0;
        }
        task->finishing = false;
        batch->failed.append(task);
        batch->view.failed++;
        if (batch->view.problem.isEmpty()) {
            batch->view.problem = problem;
        }
        if (forAll) {
            batch->view.failed = 0;
            batch->waiting = batch->failed + batch->waiting;
            for (const TaskPtr &back : batch->failed) {
                if (back->what == Task::Expand || back->what == Task::Walk) {
                    batch->expanding++;
                }
            }
            batch->failed.clear();
            stick(batch, problem);
            return;
        }
    }
    maybeFinish(batch);
}

void FileEngine::maybeFinish(const BatchPtr &batch)
{
    if (batch->waiting.isEmpty() && batch->running.isEmpty() && batch->view.state != BatchView::Finished) {
        batch->view.state = BatchView::Finished;
        batch->view.counting = false;
        if (batch->view.failed == 0) {
            batch->view.moved = batch->view.total;
        }
    }
}

void FileEngine::runTask(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token)
{
    QString problem;
    switch (task->what) {
    case Task::Expand:
        problem = runExpand(wire, batch, task, token);
        break;
    case Task::Walk:
        problem = runWalk(wire, batch, task, token);
        break;
    case Task::Send:
        problem = runUpload(wire, batch, task, token);
        break;
    default:
        problem = runSmall(wire, batch, task, token);
        break;
    }

    QMutexLocker locker(&m_Mutex);
    if (batch->dropped) {
        if (!task->sendId.isEmpty()) {
            dropUpload(batch->view.uuid, task);
        }
        if (task->part) {
            std::shared_ptr<FilePart> part = task->part;
            task->part.reset();
            m_Writer->after([part]() {
                part->discard();
            });
        }
        return;
    }
    if (token->off() || !batch->running.contains(task) || problem == QLatin1String("handled")) {
        return;
    }
    if (problem == QLatin1String("changed")) {
        startOver(batch, task);
        if (batch->running.removeOne(task)) {
            batch->waiting.prepend(task);
        }
        return;
    }
    if (FileWords::isNetwork(problem) || problem == QLatin1String("busy")) {
        batch->running.removeOne(task);
        batch->waiting.prepend(task);
        trouble(batch, QStringLiteral("lost"));
        return;
    }
    settle(batch, task, problem, {});
}

QString FileEngine::runExpand(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token)
{
    PcLink link = FileLinks::get()->link(batch->view.uuid);
    FileCallResult listed = fileCall(wire, link, token, "GET", "list", WireQuery().add("path", task->remote));
    if (!listed.ok()) {
        return listed.problem;
    }
    if (!QDir().mkpath(task->local)) {
        return QStringLiteral("local_write");
    }

    QList<TaskPtr> files;
    QList<TaskPtr> folders;
    qint64 bytes = 0;
    QSet<QString> taken;
    const QJsonArray items = listed.json().value("items").toArray();
    for (const QJsonValue &value : items) {
        FileItem item = FileItem::read(value.toObject(), task->remote);
        if (item.name.isEmpty() || (item.link && item.isFolder)) {
            continue;
        }
        QString name = FilePaths::localName(item.name);
        for (int number = 2; taken.contains(name.toLower()); number++) {
            QString end = FilePaths::extension(name);
            name = FilePaths::stem(FilePaths::localName(item.name)) + QStringLiteral(" (%1)").arg(number)
                    + (end.isEmpty() ? QString() : '.' + end);
        }
        taken.insert(name.toLower());
        auto next = std::make_shared<Task>();
        next->remote = item.path();
        next->modified = item.modified;
        next->depth = task->depth + 1;
        if (item.isFolder) {
            if (task->depth < MOST_DEPTH) {
                next->what = Task::Expand;
                next->local = QDir(task->local).filePath(name);
                folders.append(next);
            }
        }
        else {
            next->what = item.size >= BIG ? Task::Big : Task::Small;
            next->local = task->local;
            next->name = name;
            next->size = item.size;
            QFileInfo there(QDir(task->local).filePath(name));
            if (there.isFile() && there.size() == item.size
                    && qAbs(there.lastModified().toMSecsSinceEpoch() - item.modified) <= SAME_TIME_MS) {
                next->checkSame = true;
            }
            bytes += item.size;
            files.append(next);
        }
    }

    QMutexLocker locker(&m_Mutex);
    if (!batch->running.contains(task)) {
        return QStringLiteral("handled");
    }
    for (const TaskPtr &file : files) {
        batch->view.files++;
        if (file->checkSame) {
            batch->view.ready++;
            batch->view.moved += file->size;
        }
        else {
            batch->waiting.append(file);
        }
    }
    batch->view.total += bytes;
    for (const TaskPtr &folder : folders) {
        batch->waiting.prepend(folder);
        batch->expanding++;
    }
    if (task->depth == 0 && batch->view.results.size() < 200) {
        batch->view.results.append(task->local);
    }
    return {};
}

QString FileEngine::runWalk(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token)
{
    PcLink link = FileLinks::get()->link(batch->view.uuid);
    QString remote;
    for (int number = 1; number < 100; number++) {
        QString name = number == 1 ? task->name : QStringLiteral("%1 (%2)").arg(task->name).arg(number);
        FileCallResult made = fileCall(wire, link, token, "POST", "folder",
                                       WireQuery().add("path", task->remote).add("name", name));
        if (made.ok()) {
            remote = made.json().value("path").toString();
            break;
        }
        if (made.problem != QLatin1String("exists")) {
            return made.problem;
        }
        if (task->depth > 0 && number == 1) {
            remote = FilePaths::join(task->remote, name);
            break;
        }
    }
    if (remote.isEmpty()) {
        return QStringLiteral("exists");
    }

    QList<TaskPtr> files;
    QList<TaskPtr> folders;
    qint64 bytes = 0;
    const QFileInfoList entries = QDir(task->local).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QFileInfo &entry : entries) {
        if (entry.isSymLink()) {
            continue;
        }
        auto next = std::make_shared<Task>();
        next->local = entry.absoluteFilePath();
        next->remote = remote;
        next->name = entry.fileName();
        next->depth = task->depth + 1;
        if (entry.isDir()) {
            if (task->depth < MOST_DEPTH) {
                next->what = Task::Walk;
                folders.append(next);
            }
        }
        else if (entry.isFile()) {
            next->what = Task::Send;
            next->size = entry.size();
            bytes += next->size;
            files.append(next);
        }
    }

    QMutexLocker locker(&m_Mutex);
    if (!batch->running.contains(task)) {
        return QStringLiteral("handled");
    }
    batch->view.files += int(files.size());
    batch->view.total += bytes;
    batch->waiting += files;
    for (const TaskPtr &folder : folders) {
        batch->waiting.prepend(folder);
        batch->expanding++;
    }
    return {};
}

QString FileEngine::runSmall(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token)
{
    RangeAsk ask;
    ask.link = FileLinks::get()->link(batch->view.uuid);
    ask.token = token;
    ask.path = task->remote;
    if (task->part) {
        QMutexLocker locker(&m_Mutex);
        batch->view.moved -= task->counted - task->sentAt;
        task->counted = task->sentAt;
        ask.etag = task->etag;
        ask.from = task->sentAt;
    }

    QString problem;
    {
        SmallSink sink(this, batch, task, token);
        if (ask.from == 0 || ask.from < task->size) {
            problem = fetchRange(wire, ask, sink);
        }
        sink.flush();
        if (!sink.problem().isEmpty()) {
            problem = sink.problem();
        }
    }
    if (!problem.isEmpty()) {
        return problem;
    }

    QString result;
    std::shared_ptr<FilePart> part;
    {
        QMutexLocker locker(&m_Mutex);
        part = task->part;
    }
    if (!part || token->off()) {
        return QStringLiteral("cancelled");
    }
    problem = part->finish(task->stamp > 0 ? task->stamp : task->modified, &result);
    QMutexLocker locker(&m_Mutex);
    task->part.reset();
    if (!problem.isEmpty()) {
        return problem;
    }
    if (batch->running.contains(task)) {
        settle(batch, task, {}, task->depth == 0 ? result : QString());
    }
    return QStringLiteral("handled");
}

static QString newSendId()
{
    static const char letters[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    QString id;
    for (int i = 0; i < 20; i++) {
        id += QLatin1Char(letters[QRandomGenerator::system()->bounded(36)]);
    }
    return id;
}

QString FileEngine::runUpload(FileWire &wire, const BatchPtr &batch, const TaskPtr &task, const FileTokenPtr &token)
{
    PcLink link = FileLinks::get()->link(batch->view.uuid);
    QFile file(task->local);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        return QStringLiteral("local_read");
    }
    qint64 size = file.size();
    qint64 modified = QFileInfo(task->local).lastModified().toMSecsSinceEpoch();

    auto query = [&](qint64 offset) {
        return WireQuery().add("dir", task->remote).add("name", task->name).add("id", task->sendId)
                .add("offset", offset).add("total", size).add("mtime", modified);
    };
    auto place = [&](qint64 at) {
        QMutexLocker locker(&m_Mutex);
        batch->view.moved += at - task->counted;
        task->counted = at;
        task->sentAt = at;
    };

    if (!task->sendId.isEmpty() && (size != task->size || modified != task->stamp)) {
        fileCall(wire, link, token, "POST", "upload-cancel", WireQuery().add("dir", task->remote).add("id", task->sendId));
        task->sendId.clear();
    }
    {
        QMutexLocker locker(&m_Mutex);
        batch->view.total += size - task->size;
        task->size = size;
        task->stamp = modified;
    }
    qint64 at = 0;
    if (task->sendId.isEmpty()) {
        task->sendId = newSendId();
    }
    else {
        FileCallResult asked = fileCall(wire, link, token, "POST", "upload", query(-1));
        if (!asked.ok()) {
            return asked.problem;
        }
        at = qBound<qint64>(0, asked.json().value("have").toInteger(), size);
    }
    place(at);

    auto grab = [&file](qint64 from, qint64 count) {
        QByteArray data;
        if (count > 0 && file.seek(from)) {
            data = file.read(count);
        }
        return data;
    };

    bool streaming = m_Streaming;
    qint64 chunk = streaming ? 512 * 1024 : qMin<qint64>(CHUNK, qMax<qint64>(1, size));
    QByteArray now = grab(at, qMin(chunk, size - at));
    int misses = 0;
    for (;;) {
        if (now.size() != qMin(chunk, size - at)) {
            return QStringLiteral("local_read");
        }
        qint64 after = at + now.size();
        qint64 nextCount = qMin(chunk, size - after);
        std::future<QByteArray> next;
        if (nextCount > 0) {
            next = std::async(std::launch::async, grab, after, nextCount);
        }
        qint64 last = 0;
        FileCallResult sent = fileCall(wire, link, token, "POST", "upload", query(at), now, [&](qint64 count) {
            {
                QMutexLocker locker(&m_Mutex);
                moved(batch, count - last);
                task->counted += count - last;
            }
            throttle(count - last, token);
            last = count;
        });
        QByteArray following = next.valid() ? next.get() : QByteArray();
        if (!sent.ok()) {
            return sent.problem;
        }

        QJsonObject told = sent.json();
        qint64 have = told.value("have").toInteger();
        if (told.contains("name")) {
            place(size);
            QMutexLocker locker(&m_Mutex);
            task->sendId.clear();
            if (batch->running.contains(task)) {
                settle(batch, task, {}, task->depth == 0 ? FilePaths::join(task->remote, told.value("name").toString()) : QString());
            }
            return QStringLiteral("handled");
        }
        if (have == after && nextCount > 0) {
            at = have;
            now = following;
            misses = 0;
        }
        else {
            if (++misses > 4 || have < 0 || have > size) {
                return QStringLiteral("failed");
            }
            at = have;
            now = grab(at, qMin(chunk, size - at));
        }
        place(at);
        if (token->off()) {
            return QStringLiteral("cancelled");
        }
    }
}

QJsonObject FileEngine::describe(const BatchPtr &batch) const
{
    QJsonObject all;
    all["uuid"] = batch->view.uuid;
    all["title"] = batch->view.title;
    all["folder"] = batch->folder;
    all["total"] = double(batch->view.total);
    all["moved"] = double(batch->view.moved);
    QJsonArray picks;
    for (qsizetype i = 0; i < batch->picks.size(); i++) {
        const RemotePick &pick = batch->picks[i];
        QJsonObject one;
        one["path"] = pick.path;
        one["name"] = batch->localNames[i];
        one["folder"] = pick.isFolder;
        one["size"] = double(pick.size);
        one["modified"] = double(pick.modified);
        picks.append(one);
    }
    all["picks"] = picks;
    return all;
}

QJsonObject FileEngine::record()
{
    QMutexLocker locker(&m_Mutex);
    QJsonArray batches;
    for (const BatchPtr &batch : m_Batches) {
        if (batch->view.hidden || batch->view.upload || batch->view.state == BatchView::Finished) {
            continue;
        }
        batches.append(describe(batch));
        for (const TaskPtr &task : batch->running + batch->waiting + batch->failed) {
            if (task->what != Task::Big || !task->part || task->size < KEEP) {
                continue;
            }
            QJsonObject one;
            one["uuid"] = batch->view.uuid;
            one["remote"] = task->remote;
            one["local"] = task->local;
            one["size"] = double(task->size);
            one["etag"] = QString::fromLatin1(task->etag);
            one["stamp"] = double(task->stamp);
            one["spans"] = (batch->view.over() && task->lanes == 0 ? task->written : task->safe).toJson();
            m_Parts.insert(task->part->partPath(), one);
        }
    }
    QJsonObject parts;
    for (auto entry = m_Parts.constBegin(); entry != m_Parts.constEnd(); ++entry) {
        parts.insert(entry.key(), entry.value());
    }
    QJsonObject all;
    all["batches"] = batches;
    all["parts"] = parts;
    return all;
}

void FileEngine::restore(const QJsonObject &from)
{
    QMutexLocker locker(&m_Mutex);
    const QJsonObject parts = from.value("parts").toObject();
    for (auto entry = parts.constBegin(); entry != parts.constEnd(); ++entry) {
        if (QFileInfo(entry.key()).isFile()) {
            m_Parts.insert(entry.key(), entry.value().toObject());
        }
    }

    const QJsonArray batches = from.value("batches").toArray();
    for (const QJsonValue &value : batches) {
        QJsonObject saved = value.toObject();
        auto batch = std::make_shared<Batch>();
        batch->view.id = m_NextId++;
        batch->view.uuid = saved.value("uuid").toString();
        batch->view.title = saved.value("title").toString();
        batch->view.place = saved.value("folder").toString();
        batch->folder = batch->view.place;
        batch->view.state = BatchView::Stuck;
        batch->view.problem = QStringLiteral("paused");
        const QJsonArray picks = saved.value("picks").toArray();
        for (const QJsonValue &one : picks) {
            QJsonObject told = one.toObject();
            RemotePick pick;
            pick.path = told.value("path").toString();
            pick.name = told.value("name").toString();
            pick.isFolder = told.value("folder").toBool();
            pick.size = told.value("size").toInteger();
            pick.modified = told.value("modified").toInteger();
            QString name = FilePaths::localName(pick.name);
            if (pick.path.isEmpty() || pick.name.isEmpty()) {
                continue;
            }
            batch->picks.append(pick);
            batch->localNames.append(name);

            auto task = std::make_shared<Task>();
            task->remote = pick.path;
            task->modified = pick.modified;
            if (pick.isFolder) {
                task->what = Task::Expand;
                task->local = QDir(batch->folder).filePath(name);
                batch->expanding++;
                batch->waiting.append(task);
                continue;
            }
            task->what = pick.size >= BIG ? Task::Big : Task::Small;
            task->local = batch->folder;
            task->name = name;
            task->size = pick.size;
            batch->view.files++;
            batch->view.total += pick.size;
            QFileInfo there(QDir(batch->folder).filePath(name));
            if (there.isFile() && there.size() == pick.size
                    && qAbs(there.lastModified().toMSecsSinceEpoch() - pick.modified) <= SAME_TIME_MS) {
                batch->view.ready++;
                batch->view.moved += pick.size;
                continue;
            }
            if (task->what == Task::Big) {
                adopt(batch, task);
            }
            batch->waiting.append(task);
        }
        if (!batch->waiting.isEmpty()) {
            m_Batches.append(batch);
        }
    }
}
