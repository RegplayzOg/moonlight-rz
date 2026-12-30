#pragma once

#include "filewire.h"

#include <QList>
#include <QMutex>
#include <QString>
#include <QThread>
#include <QWaitCondition>

#include <functional>

class FileCrew
{
public:
    using Step = std::function<int(FileWire &wire, int lane)>;

    static constexpr int SLEEP = -1;

    FileCrew(const QString &name, int lanes, Step step);
    ~FileCrew();

    void wake();
    void dismiss();
    void stop();

private:
    void run(int lane);

    Step m_Step;
    QMutex m_Mutex;
    QWaitCondition m_Wake;
    quint64 m_Calls = 0;
    bool m_Stop = false;
    QList<QThread *> m_Threads;
};
