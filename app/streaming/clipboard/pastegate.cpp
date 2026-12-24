#include "pastegate.h"

#include <Limelight.h>

PasteGate::PasteGate(PasteSource* source, SendKey send, Clock clock, Arm arm)
    : m_Source(source),
      m_Send(std::move(send)),
      m_Clock(std::move(clock)),
      m_Arm(std::move(arm))
{
}

void PasteGate::key(short keyCode, char action, char modifiers, char flags)
{
    QMutexLocker locker(&m_Lock);
    bool down = action == KEY_ACTION_DOWN;

    if (!m_Queue.isEmpty()) {
        if (down && isDownQueued(keyCode)) {
            return;
        }

        m_Queue.append({keyCode, action, modifiers, flags});
        if (m_Queue.size() >= MaxQueued) {
            flushLocked();
        }
        return;
    }

    int vk = keyCode & 0xFF;
    bool paste = down &&
            ((vk == 0x56 && (modifiers & MODIFIER_CTRL) && !(modifiers & MODIFIER_ALT)) ||
             (vk == 0x2D && (modifiers & MODIFIER_SHIFT)));

    quint64 generation = 0;
    qsizetype bytes = 0;
    if (paste && !m_Closed && m_Source->beginGate(m_LastGated, generation, bytes)) {
        m_Generation = generation;
        if (generation != 0) {
            m_LastGated = generation;
        }
        m_Start = m_Clock();
        m_Deadline = m_Start + (bytes > LargeBytes ? LargeTimeoutMs : TimeoutMs);
        m_Queue.append({keyCode, action, modifiers, flags});
        m_Arm((int)(m_Deadline - m_Start));
        return;
    }

    m_Send(keyCode, action, modifiers, flags);
}

void PasteGate::poll()
{
    QMutexLocker locker(&m_Lock);

    if (m_Queue.isEmpty()) {
        return;
    }

    qint64 now = m_Clock();
    quint64 generation = m_Generation;
    qsizetype bytes = 0;
    if (now >= m_Deadline || !m_Source->holdGate(generation, bytes)) {
        flushLocked();
        return;
    }

    if (generation != m_Generation) {
        if (generation == m_LastGated) {
            flushLocked();
            return;
        }
        m_Generation = generation;
        m_LastGated = generation;
        if (bytes > LargeBytes) {
            m_Deadline = m_Start + LargeTimeoutMs;
        }
    }

    m_Arm((int)(m_Deadline - now));
}

void PasteGate::flush()
{
    QMutexLocker locker(&m_Lock);
    flushLocked();
}

void PasteGate::close()
{
    QMutexLocker locker(&m_Lock);
    flushLocked();
    m_Closed = true;
}

void PasteGate::flushLocked()
{
    for (const Key& k : std::as_const(m_Queue)) {
        m_Send(k.keyCode, k.action, k.modifiers, k.flags);
    }
    m_Queue.clear();
}

bool PasteGate::isDownQueued(short keyCode) const
{
    for (auto it = m_Queue.crbegin(); it != m_Queue.crend(); ++it) {
        if (it->keyCode == keyCode) {
            return it->action == KEY_ACTION_DOWN;
        }
    }

    return false;
}
