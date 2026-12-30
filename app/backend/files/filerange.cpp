#include "filerange.h"

static constexpr qint64 WARM_UP_MS = 700;
static constexpr qint64 MEASURE_MS = 1300;
static constexpr double WORTH_IT = 1.08;

static qint64 totalOf(const QByteArray &contentRange)
{
    qsizetype slash = contentRange.lastIndexOf('/');
    bool known = false;
    qint64 total = slash >= 0 ? contentRange.mid(slash + 1).toLongLong(&known) : -1;
    return known ? total : -1;
}

static qint64 startOf(const QByteArray &contentRange)
{
    qsizetype space = contentRange.indexOf(' ');
    qsizetype dash = contentRange.indexOf('-');
    bool known = false;
    qint64 start = space >= 0 && dash > space ? contentRange.mid(space + 1, dash - space - 1).toLongLong(&known) : -1;
    return known ? start : -1;
}

QString fetchRange(FileWire &wire, const RangeAsk &ask, RangeSink &sink)
{
    WireFields fields;
    bool partial = ask.from > 0 || ask.to >= 0;
    if (partial) {
        fields.append({ "Range", "bytes=" + QByteArray::number(ask.from) + '-'
                        + (ask.to >= 0 ? QByteArray::number(ask.to - 1) : QByteArray()) });
        if (!ask.etag.isEmpty()) {
            fields.append({ "If-Range", ask.etag });
        }
    }

    WireQuery query;
    query.add("path", ask.path);
    if (!wire.ask(ask.link, ask.token, "GET", "get", query, fields)) {
        return FileWire::faultCode(wire.fault());
    }

    const WireAnswer &answer = wire.answer();
    if (answer.status == 416) {
        qint64 size = totalOf(answer.field("content-range"));
        wire.readAll(64 * 1024);
        if (size == 0 && ask.from == 0) {
            RangeTold told;
            told.size = 0;
            told.etag = answer.field("etag");
            told.modified = answer.field("x-file-time").toLongLong();
            sink.opened(told);
            return {};
        }
        return QStringLiteral("changed");
    }
    if (answer.status != 200 && answer.status != 206) {
        QByteArray body = wire.readAll(256 * 1024);
        QString code = wire.problem(body);
        return code.isEmpty() ? QStringLiteral("failed") : code;
    }

    RangeTold told;
    told.etag = answer.field("etag");
    told.modified = answer.field("x-file-time").toLongLong();
    if (answer.status == 206) {
        QByteArray span = answer.field("content-range");
        told.size = totalOf(span);
        if (told.size < 0 || startOf(span) != ask.from) {
            wire.drop();
            return QStringLiteral("changed");
        }
    }
    else {
        told.size = answer.length;
        if (answer.field("content-type").startsWith("text/xml") && told.etag.isEmpty()) {
            QByteArray body = wire.readAll(256 * 1024);
            return body.contains("401") ? QStringLiteral("not_paired") : QStringLiteral("no_files");
        }
        if (ask.from > 0) {
            wire.drop();
            return QStringLiteral("changed");
        }
    }
    if (!ask.etag.isEmpty() && !told.etag.isEmpty() && told.etag != ask.etag) {
        wire.drop();
        return QStringLiteral("changed");
    }
    if (!sink.opened(told)) {
        wire.drop();
        return QStringLiteral("stopped");
    }

    qint64 left = answer.length;
    if (answer.status == 200 && ask.to >= 0) {
        left = qMin(left, ask.to);
    }
    while (left > 0) {
        qint64 most = 0;
        char *target = sink.room(&most);
        if (!target || most <= 0) {
            wire.drop();
            return QStringLiteral("stopped");
        }
        qint64 count = wire.read(target, qMin(most, left));
        if (count < 0) {
            return FileWire::faultCode(wire.fault());
        }
        if (count == 0) {
            wire.drop();
            return QStringLiteral("lost");
        }
        left -= count;
        if (!sink.took(count)) {
            if (left > 0) {
                wire.drop();
            }
            else {
                wire.finish();
            }
            return QStringLiteral("stopped");
        }
    }
    wire.finish();
    return {};
}

LaneTuner::LaneTuner(int first, int most)
    : m_First(first), m_Most(most), m_Lanes(first)
{
}

void LaneTuner::restart(qint64 nowMs, qint64 bytes)
{
    m_Lanes = m_First;
    m_Settled = m_Lanes >= m_Most;
    m_Best = 0;
    m_ChangedAt = nowMs;
    m_FromMs = -1;
    m_FromBytes = bytes;
}

void LaneTuner::rest(qint64 nowMs)
{
    if (!m_Settled) {
        m_ChangedAt = nowMs;
        m_FromMs = -1;
    }
}

void LaneTuner::sample(qint64 nowMs, qint64 bytes)
{
    if (m_ChangedAt < 0) {
        restart(nowMs, bytes);
        return;
    }
    if (m_Settled || nowMs - m_ChangedAt < WARM_UP_MS) {
        return;
    }
    if (m_FromMs < 0) {
        m_FromMs = nowMs;
        m_FromBytes = bytes;
        return;
    }
    if (nowMs - m_FromMs < MEASURE_MS) {
        return;
    }

    double speed = double(bytes - m_FromBytes) / double(nowMs - m_FromMs);
    if (m_Best > 0 && speed < m_Best * WORTH_IT) {
        m_Lanes--;
        m_Settled = true;
    }
    else {
        m_Best = speed;
        if (m_Lanes < m_Most) {
            m_Lanes++;
        }
        else {
            m_Settled = true;
        }
    }
    m_ChangedAt = nowMs;
    m_FromMs = -1;
}
