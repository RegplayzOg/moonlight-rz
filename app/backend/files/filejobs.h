#pragma once

#include "filelinks.h"

#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariant>

class FileJobs : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(int heldCount READ heldCount NOTIFY heldChanged)
    Q_PROPERTY(bool heldMove READ heldMove NOTIFY heldChanged)
    Q_PROPERTY(QString heldText READ heldText NOTIFY heldChanged)
    Q_PROPERTY(QString heldUuid READ heldUuid NOTIFY heldChanged)
    Q_PROPERTY(QString heldFrom READ heldFrom NOTIFY heldChanged)

public:
    explicit FileJobs(QObject *parent = nullptr);

    bool working() const
    {
        return m_Working;
    }

    QString text() const;
    double progress() const;
    int heldCount() const;
    bool heldMove() const;
    QString heldText() const;
    QString heldUuid() const;
    QString heldFrom() const;

    Q_INVOKABLE void hold(const QString &uuid, const QStringList &paths, bool move);
    Q_INVOKABLE void letGo();
    Q_INVOKABLE void paste(const QString &uuid, const QString &folder);
    Q_INVOKABLE void remove(const QString &uuid, const QStringList &paths, bool erase);
    Q_INVOKABLE void cancel();

signals:
    void changed();
    void heldChanged();
    void finished(const QString &uuid, const QString &op, int count, const QString &code);
    void noRecycleBin(const QString &uuid, const QStringList &paths);

private:
    void start(const QString &uuid, const QString &op, const QStringList &paths, const QString &folder);
    void poll();
    void take(const QString &problem, const QJsonObject &told);
    void end(const QString &problem);

    bool m_Working = false;
    QString m_Uuid;
    QString m_Op;
    QStringList m_Paths;
    QStringList m_Rest;
    QString m_Folder;
    QString m_Id;
    int m_At = 0;
    int m_Of = 0;
    int m_Misses = 0;
    bool m_Stopping = false;
    QTimer m_Timer;
    QString m_HeldUuid;
    QStringList m_Held;
    bool m_HeldMove = false;
};
