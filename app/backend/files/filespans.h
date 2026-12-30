#pragma once

#include <QJsonArray>
#include <QList>

struct FileSpan
{
    qint64 from = 0;
    qint64 to = 0;

    qint64 size() const
    {
        return to - from;
    }
};

class FileSpans
{
public:
    void add(qint64 from, qint64 to);
    void remove(qint64 from, qint64 to);
    void clear();
    qint64 total() const;
    bool covers(qint64 from, qint64 to) const;
    bool gap(qint64 from, qint64 end, FileSpan *found) const;
    const QList<FileSpan> &spans() const
    {
        return m_Spans;
    }

    QJsonArray toJson() const;
    static FileSpans fromJson(const QJsonArray &from, qint64 size);

private:
    QList<FileSpan> m_Spans;
};
