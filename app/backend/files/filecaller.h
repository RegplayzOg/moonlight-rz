#pragma once

#include "filecrew.h"

#include <QObject>
#include <QPointer>

#include <functional>
#include <memory>

class FileCaller : public QObject
{
    Q_OBJECT

public:
    using Work = std::function<void(FileWire &wire, const FileTokenPtr &token)>;
    using Then = std::function<void()>;

    static FileCaller *get();

    FileTokenPtr run(QObject *context, Work work, Then then);
    void halt();

private:
    struct Job
    {
        Work work;
        Then then;
        QPointer<QObject> context;
        FileTokenPtr token;
    };

    FileCaller();
    int step(FileWire &wire);

    QMutex m_Mutex;
    QList<Job> m_Jobs;
    QList<FileTokenPtr> m_Running;
    std::unique_ptr<FileCrew> m_Crew;
};
