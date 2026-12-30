#pragma once

#include "filewire.h"

struct RangeAsk
{
    PcLink link;
    FileTokenPtr token;
    QString path;
    QByteArray etag;
    qint64 from = 0;
    qint64 to = -1;
};

struct RangeTold
{
    qint64 size = -1;
    qint64 modified = 0;
    QByteArray etag;
};

class RangeSink
{
public:
    virtual ~RangeSink() = default;
    virtual bool opened(const RangeTold &told) = 0;
    virtual char *room(qint64 *most) = 0;
    virtual bool took(qint64 count) = 0;
};

QString fetchRange(FileWire &wire, const RangeAsk &ask, RangeSink &sink);

class LaneTuner
{
public:
    LaneTuner(int first, int most);

    int lanes() const
    {
        return m_Lanes;
    }

    bool settled() const
    {
        return m_Settled;
    }

    void sample(qint64 nowMs, qint64 bytes);
    void restart(qint64 nowMs, qint64 bytes);
    void rest(qint64 nowMs);

private:
    int m_First;
    int m_Most;
    int m_Lanes;
    bool m_Settled = false;
    qint64 m_ChangedAt = -1;
    qint64 m_FromMs = -1;
    qint64 m_FromBytes = 0;
    double m_Best = 0;
};
