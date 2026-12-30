#include "filecrew.h"

static constexpr int KEEP_OPEN_MS = 4000;

FileCrew::FileCrew(const QString &name, int lanes, Step step)
    : m_Step(std::move(step))
{
    for (int lane = 0; lane < lanes; lane++) {
        QThread *thread = QThread::create([this, lane]() {
            run(lane);
        });
        thread->setObjectName(name + ' ' + QString::number(lane + 1));
        m_Threads.append(thread);
        thread->start();
    }
}

FileCrew::~FileCrew()
{
    stop();
}

void FileCrew::wake()
{
    QMutexLocker locker(&m_Mutex);
    m_Calls++;
    m_Wake.wakeAll();
}

void FileCrew::dismiss()
{
    QMutexLocker locker(&m_Mutex);
    m_Stop = true;
    m_Calls++;
    m_Wake.wakeAll();
}

void FileCrew::stop()
{
    dismiss();
    for (QThread *thread : m_Threads) {
        thread->wait();
        delete thread;
    }
    m_Threads.clear();
}

void FileCrew::run(int lane)
{
    FileWire wire;
    for (;;) {
        quint64 seen;
        {
            QMutexLocker locker(&m_Mutex);
            if (m_Stop) {
                return;
            }
            seen = m_Calls;
        }

        int pause = m_Step(wire, lane);
        if (pause == 0) {
            continue;
        }

        QMutexLocker locker(&m_Mutex);
        if (pause > 0) {
            if (m_Calls == seen && !m_Stop) {
                m_Wake.wait(&m_Mutex, pause);
            }
            continue;
        }
        if (m_Calls == seen && !m_Stop && !m_Wake.wait(&m_Mutex, KEEP_OPEN_MS)) {
            locker.unlock();
            wire.drop();
            locker.relock();
            while (m_Calls == seen && !m_Stop) {
                m_Wake.wait(&m_Mutex);
            }
        }
    }
}
