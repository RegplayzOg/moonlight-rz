#pragma once

#include <QList>
#include <QMutex>

#include <functional>

class PasteSource
{
public:
    virtual ~PasteSource() = default;

    virtual bool beginGate(quint64 lastGated, quint64& generation, qsizetype& bytes) = 0;

    virtual bool holdGate(quint64& generation, qsizetype& bytes) = 0;
};

class PasteGate
{
public:
    using SendKey = std::function<void(short keyCode, char action, char modifiers, char flags)>;
    using Arm = std::function<void(int delayMs)>;
    using Clock = std::function<qint64()>;

    static constexpr int TimeoutMs = 1000;
    static constexpr int LargeTimeoutMs = 2000;
    static constexpr qsizetype LargeBytes = 32768;
    static constexpr int MaxQueued = 256;

    PasteGate(PasteSource* source, SendKey send, Clock clock, Arm arm);

    void key(short keyCode, char action, char modifiers, char flags);

    void poll();

    void flush();

    void close();

private:
    struct Key {
        short keyCode;
        char action;
        char modifiers;
        char flags;
    };

    void flushLocked();

    bool isDownQueued(short keyCode) const;

    QMutex m_Lock;
    PasteSource* m_Source;
    SendKey m_Send;
    Clock m_Clock;
    Arm m_Arm;
    QList<Key> m_Queue;
    bool m_Closed = false;
    qint64 m_Start = 0;
    qint64 m_Deadline = 0;
    quint64 m_Generation = 0;
    quint64 m_LastGated = 0;
};
