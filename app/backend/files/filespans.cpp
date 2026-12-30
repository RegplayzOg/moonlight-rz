#include "filespans.h"

void FileSpans::add(qint64 from, qint64 to)
{
    if (to <= from) {
        return;
    }
    qsizetype at = 0;
    while (at < m_Spans.size() && m_Spans[at].to < from) {
        at++;
    }
    while (at < m_Spans.size() && m_Spans[at].from <= to) {
        from = qMin(from, m_Spans[at].from);
        to = qMax(to, m_Spans[at].to);
        m_Spans.removeAt(at);
    }
    m_Spans.insert(at, { from, to });
}

void FileSpans::remove(qint64 from, qint64 to)
{
    QList<FileSpan> kept;
    for (const FileSpan &span : m_Spans) {
        if (span.to <= from || span.from >= to) {
            kept.append(span);
            continue;
        }
        if (span.from < from) {
            kept.append({ span.from, from });
        }
        if (span.to > to) {
            kept.append({ to, span.to });
        }
    }
    m_Spans = kept;
}

void FileSpans::clear()
{
    m_Spans.clear();
}

qint64 FileSpans::total() const
{
    qint64 sum = 0;
    for (const FileSpan &span : m_Spans) {
        sum += span.size();
    }
    return sum;
}

bool FileSpans::covers(qint64 from, qint64 to) const
{
    if (to <= from) {
        return true;
    }
    for (const FileSpan &span : m_Spans) {
        if (span.from <= from && span.to >= to) {
            return true;
        }
    }
    return false;
}

bool FileSpans::gap(qint64 from, qint64 end, FileSpan *found) const
{
    qint64 at = from;
    for (const FileSpan &span : m_Spans) {
        if (span.to <= at) {
            continue;
        }
        if (span.from > at) {
            if (at >= end) {
                return false;
            }
            *found = { at, qMin(end, span.from) };
            return true;
        }
        at = span.to;
    }
    if (at >= end) {
        return false;
    }
    *found = { at, end };
    return true;
}

QJsonArray FileSpans::toJson() const
{
    QJsonArray all;
    for (const FileSpan &span : m_Spans) {
        all.append(double(span.from));
        all.append(double(span.to));
    }
    return all;
}

FileSpans FileSpans::fromJson(const QJsonArray &from, qint64 size)
{
    FileSpans spans;
    for (qsizetype i = 0; i + 1 < from.size(); i += 2) {
        qint64 start = from.at(i).toInteger(-1);
        qint64 end = from.at(i + 1).toInteger(-1);
        if (start >= 0 && end > start && end <= size) {
            spans.add(start, end);
        }
    }
    return spans;
}
