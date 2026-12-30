#include "filecaller.h"

FileCaller *FileCaller::get()
{
    static FileCaller caller;
    return &caller;
}

FileCaller::FileCaller()
{
    m_Crew = std::make_unique<FileCrew>(QStringLiteral("File list"), 3, [this](FileWire &wire, int) {
        return step(wire);
    });
}

FileTokenPtr FileCaller::run(QObject *context, Work work, Then then)
{
    FileTokenPtr token = newFileToken();
    if (!m_Crew) {
        token->cancel();
        return token;
    }
    {
        QMutexLocker locker(&m_Mutex);
        m_Jobs.append({ std::move(work), std::move(then), context, token });
    }
    m_Crew->wake();
    return token;
}

int FileCaller::step(FileWire &wire)
{
    Job job;
    {
        QMutexLocker locker(&m_Mutex);
        while (!m_Jobs.isEmpty() && m_Jobs.first().token->off()) {
            m_Jobs.removeFirst();
        }
        if (m_Jobs.isEmpty()) {
            return FileCrew::SLEEP;
        }
        job = m_Jobs.takeFirst();
        m_Running.append(job.token);
    }

    job.work(wire, job.token);

    {
        QMutexLocker locker(&m_Mutex);
        m_Running.removeOne(job.token);
    }
    QMetaObject::invokeMethod(this, [then = std::move(job.then), context = job.context, token = job.token]() {
        if (context && !token->off()) {
            then();
        }
    }, Qt::QueuedConnection);
    return 0;
}

void FileCaller::halt()
{
    {
        QMutexLocker locker(&m_Mutex);
        m_Jobs.clear();
        for (const FileTokenPtr &token : m_Running) {
            token->cancel();
        }
    }
    m_Crew.reset();
}
