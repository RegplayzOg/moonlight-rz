#include "filestream.h"

#include "filewords.h"

#include <algorithm>
#include <cstring>

static constexpr int MOST_HEADS = 3;
static constexpr qint64 SIDE_AHEAD = 1024 * 1024;
static constexpr qint64 SIDE_LIFE_MS = 8000;
static constexpr qint64 HURRY = 4 * 1024 * 1024;
static constexpr int LONGEST_RUN = 16;

class FileStream::Sink : public RangeSink
{
public:
    Sink(FileStream *stream, FileSpan span, const QList<BlockPtr> &blocks)
        : m_Stream(stream), m_At(span.from), m_End(span.to), m_First(span.from / BLOCK), m_Blocks(blocks)
    {
    }

    bool opened(const RangeTold &told) override
    {
        QMutexLocker locker(&m_Stream->m_Mutex);
        if (!m_Stream->m_Opened) {
            m_Stream->m_Opened = true;
            m_Stream->m_Etag = told.etag;
            if (m_Stream->m_Size != told.size) {
                m_Stream->m_Size = told.size;
                m_Stream->m_Blocks.clear();
                m_Lost = true;
            }
            m_Stream->m_Arrived.wakeAll();
            return !m_Lost;
        }
        return told.size == m_Stream->m_Size;
    }

    char *room(qint64 *most) override
    {
        QMutexLocker locker(&m_Stream->m_Mutex);
        m_Block = m_Blocks.value(m_At / BLOCK - m_First);
        if (!m_Block) {
            return nullptr;
        }
        *most = m_Block->data.size() - m_Block->filled;
        return m_Block->data.data() + m_Block->filled;
    }

    bool took(qint64 count) override
    {
        QMutexLocker locker(&m_Stream->m_Mutex);
        m_Block->filled += count;
        m_Block->touched = m_Stream->m_Clock.elapsed();
        m_At += count;
        m_Stream->m_Fetched += count;
        m_Stream->m_Troubles = 0;
        m_Stream->m_TroubleSince = -1;
        m_Stream->m_Arrived.wakeAll();
        if (m_Stream->m_Token->off()) {
            return false;
        }
        return m_End - m_At < 2 * BLOCK || m_Stream->wanted(m_At);
    }

private:
    FileStream *m_Stream;
    qint64 m_At;
    qint64 m_End;
    qint64 m_First;
    QList<BlockPtr> m_Blocks;
    bool m_Lost = false;
    BlockPtr m_Block;
};

FileStream::FileStream(const QString &uuid, const QString &path, qint64 size)
    : m_Uuid(uuid), m_Path(path), m_Size(size)
{
    m_Clock.start();
    m_Heads.append({ 0, 0 });
    m_Crew = std::make_unique<FileCrew>(QStringLiteral("File player"), LANES, [this](FileWire &wire, int) {
        return step(wire);
    });
}

FileStream::~FileStream()
{
    close();
    m_Crew->stop();
}

void FileStream::close()
{
    m_Token->cancel();
    QMutexLocker locker(&m_Mutex);
    m_Arrived.wakeAll();
}

QString FileStream::problem() const
{
    QMutexLocker locker(&m_Mutex);
    return m_Problem;
}

bool FileStream::ready() const
{
    static constexpr qint64 ENOUGH = 2 * 1024 * 1024;
    QMutexLocker locker(&m_Mutex);
    if (!m_Problem.isEmpty() || m_Size < 0) {
        return !m_Problem.isEmpty();
    }
    qint64 end = qMin(m_Size, m_Heads[0].at + ENOUGH);
    for (qint64 index = m_Heads[0].at / BLOCK; index * BLOCK < end; index++) {
        BlockPtr block = m_Blocks.value(index);
        if (!block || block->filled < qMin(length(index), end - index * BLOCK)) {
            return false;
        }
    }
    return true;
}

qint64 FileStream::fetched() const
{
    QMutexLocker locker(&m_Mutex);
    return m_Fetched;
}

qint64 FileStream::kept() const
{
    QMutexLocker locker(&m_Mutex);
    return m_Blocks.size() * BLOCK;
}

qint64 FileStream::length(qint64 index) const
{
    return qBound<qint64>(0, m_Size - index * BLOCK, BLOCK);
}

qint64 FileStream::reach(int head) const
{
    if (head == 0) {
        return AHEAD;
    }
    return m_Clock.elapsed() - m_Heads[head].touched < SIDE_LIFE_MS ? SIDE_AHEAD : 0;
}

bool FileStream::wanted(qint64 at) const
{
    for (int i = 0; i < m_Heads.size(); i++) {
        if (at >= m_Heads[i].at - BLOCK && at < m_Heads[i].at + reach(i)) {
            return true;
        }
    }
    return false;
}

void FileStream::moveHead(qint64 at, qint64 end)
{
    for (int i = 0; i < m_Heads.size(); i++) {
        if (at >= m_Heads[i].at - BLOCK && at <= m_Heads[i].at + 2 * BLOCK) {
            Head head = m_Heads.takeAt(i);
            head.at = end;
            head.touched = m_Clock.elapsed();
            m_Heads.prepend(head);
            return;
        }
    }
    m_Heads.prepend({ at, m_Clock.elapsed() });
    if (m_Heads.size() > MOST_HEADS) {
        m_Heads.removeLast();
    }
    m_Run = 1;
}

bool FileStream::plan(FileSpan *span)
{
    if (m_Size < 0 || !m_Opened) {
        if (m_Opening) {
            return false;
        }
        m_Opening = true;
        qint64 index = m_Size > 0 ? m_Heads[0].at / BLOCK : 0;
        *span = { index * BLOCK, m_Size > 0 ? qMin(m_Size, (index + 4) * BLOCK) : 4 * BLOCK };
        return true;
    }

    for (int i = 0; i < m_Heads.size(); i++) {
        qint64 far = qMin(m_Size, m_Heads[i].at + reach(i));
        for (qint64 index = qMax<qint64>(0, m_Heads[i].at) / BLOCK; index * BLOCK < far; index++) {
            BlockPtr block = m_Blocks.value(index);
            if (block && (block->claimed || block->filled >= length(index))) {
                continue;
            }
            qint64 last = index + 1;
            while (last - index < m_Run && last * BLOCK < far && !m_Blocks.contains(last)) {
                last++;
            }
            bool endOfFile = last * BLOCK >= m_Size;
            if (last - index < qMin(m_Run, 4) && !endOfFile && index * BLOCK > m_Heads[i].at + HURRY) {
                break;
            }
            *span = { index * BLOCK + (block ? block->filled : 0), qMin(m_Size, last * BLOCK) };
            m_Run = qMin(LONGEST_RUN, m_Run * 2);
            return true;
        }
    }
    return false;
}

void FileStream::trim()
{
    qint64 most = MOST_KEPT / BLOCK;
    if (m_Blocks.size() <= most) {
        return;
    }
    QList<QPair<qint64, qint64>> spare;
    for (auto entry = m_Blocks.constBegin(); entry != m_Blocks.constEnd(); ++entry) {
        if (!entry.value()->claimed && !wanted(entry.key() * BLOCK)) {
            spare.append({ entry.value()->touched, entry.key() });
        }
    }
    std::sort(spare.begin(), spare.end());
    for (const auto &old : spare) {
        if (m_Blocks.size() <= most) {
            break;
        }
        m_Blocks.remove(old.second);
    }
}

int FileStream::step(FileWire &wire)
{
    FileSpan span;
    RangeAsk ask;
    QList<BlockPtr> mine;
    {
        QMutexLocker locker(&m_Mutex);
        if (m_Token->off() || !m_Problem.isEmpty()) {
            return FileCrew::SLEEP;
        }
        qint64 now = m_Clock.elapsed();
        if (m_NotBefore > now) {
            return int(m_NotBefore - now) + 1;
        }
        if (m_Flying >= m_Tuner.lanes()) {
            m_Tuner.sample(now, m_Fetched);
            return m_Flying >= m_Tuner.lanes() ? 150 : 0;
        }
        if (!plan(&span)) {
            m_Tuner.rest(now);
            return 400;
        }
        if (m_Size >= 0) {
            for (qint64 index = span.from / BLOCK; index * BLOCK < span.to; index++) {
                BlockPtr &block = m_Blocks[index];
                if (!block) {
                    block = std::make_shared<Block>();
                    block->data = QByteArray(length(index), Qt::Uninitialized);
                }
                block->claimed = true;
                block->touched = now;
                mine.append(block);
            }
            trim();
        }
        m_Flying++;
        ask.token = m_Token;
        ask.etag = m_Etag;
    }

    ask.link = FileLinks::get()->link(m_Uuid);
    ask.path = m_Path;
    ask.from = span.from;
    ask.to = span.to;
    Sink sink(this, span, mine);
    QString problem = fetchRange(wire, ask, sink);

    QMutexLocker locker(&m_Mutex);
    m_Flying--;
    m_Opening = false;
    for (qsizetype i = 0; i < mine.size(); i++) {
        qint64 index = span.from / BLOCK + i;
        mine[i]->claimed = false;
        if (mine[i]->filled == 0 && m_Blocks.value(index) == mine[i]) {
            m_Blocks.remove(index);
        }
    }
    if (!problem.isEmpty() && problem != QLatin1String("stopped") && !m_Token->off()) {
        if (!FileWords::isNetwork(problem) && problem != QLatin1String("busy")) {
            m_Problem = problem;
        }
        else {
            qint64 now = m_Clock.elapsed();
            if (m_TroubleSince < 0) {
                m_TroubleSince = now;
            }
            if (now - m_TroubleSince > GIVE_UP_MS) {
                m_Problem = QStringLiteral("lost");
            }
            else if (m_NotBefore <= now) {
                m_Troubles++;
                m_NotBefore = now + qMin(4000, 250 << qMin(m_Troubles - 1, 4));
            }
        }
        m_Arrived.wakeAll();
    }
    return 0;
}

qint64 FileStream::size()
{
    QMutexLocker locker(&m_Mutex);
    while (m_Size < 0 && !m_Token->off() && m_Problem.isEmpty()) {
        m_Arrived.wait(&m_Mutex, 100);
    }
    return qMax<qint64>(0, m_Size);
}

qint64 FileStream::read(qint64 at, char *target, qint64 most)
{
    if (most <= 0) {
        return 0;
    }
    qint64 whole = size();
    QMutexLocker locker(&m_Mutex);
    if (at >= whole) {
        return m_Token->off() || !m_Problem.isEmpty() ? -1 : 0;
    }

    qint64 index = at / BLOCK;
    qint64 inside = at - index * BLOCK;
    bool marked = false;
    bool called = false;
    for (;;) {
        if (m_Token->off()) {
            break;
        }
        BlockPtr block = m_Blocks.value(index);
        if (block && block->filled > inside) {
            qint64 count = qMin(most, block->filled - inside);
            memcpy(target, block->data.constData() + inside, count);
            block->touched = m_Clock.elapsed();
            qint64 before = m_Heads[0].at / BLOCK;
            moveHead(at, at + count);
            bool stepped = m_Heads[0].at / BLOCK != before;
            if (marked) {
                m_Waiting--;
            }
            locker.unlock();
            if (stepped) {
                m_Crew->wake();
            }
            return count;
        }
        if (!m_Problem.isEmpty()) {
            break;
        }
        if (!marked) {
            marked = true;
            if (m_Waiting++ == 0) {
                m_WaitingSince = m_Clock.elapsed();
            }
        }
        if (!called) {
            called = true;
            moveHead(at, at);
            locker.unlock();
            m_Crew->wake();
            locker.relock();
            continue;
        }
        m_Arrived.wait(&m_Mutex, 100);
    }
    if (marked) {
        m_Waiting--;
    }
    return -1;
}

FileDevice::FileDevice(const std::shared_ptr<FileStream> &stream, QObject *parent)
    : QIODevice(parent), m_Stream(stream)
{
    open(QIODevice::ReadOnly | QIODevice::Unbuffered);
}

qint64 FileDevice::size() const
{
    return m_Stream->size();
}

bool FileDevice::atEnd() const
{
    return pos() >= size() && !m_Stream->closed();
}

qint64 FileDevice::bytesAvailable() const
{
    return qMax<qint64>(0, size() - pos());
}

qint64 FileDevice::readData(char *data, qint64 most)
{
    return m_Stream->read(pos(), data, most);
}

qint64 FileDevice::writeData(const char *, qint64)
{
    return -1;
}
