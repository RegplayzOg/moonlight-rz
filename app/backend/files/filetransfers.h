#pragma once

#include "fileengine.h"

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QHash>
#include <QTimer>

#include <memory>

class FileTransfers : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY changed)
    Q_PROPERTY(int active READ active NOTIFY changed)
    Q_PROPERTY(int troubled READ troubled NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(int onlyShown READ onlyShown NOTIFY changed)
    Q_PROPERTY(int onlyStuck READ onlyStuck NOTIFY changed)
    Q_PROPERTY(QString onlyStuckWord READ onlyStuckWord NOTIFY changed)
    Q_PROPERTY(bool clearable READ clearable NOTIFY changed)

public:
    enum Role
    {
        IdRole = Qt::UserRole,
        TitleRole,
        UploadRole,
        StateRole,
        ProgressRole,
        CountingRole,
        DetailRole,
        ShowRole,
        RetryRole,
        WordRole,
    };

    explicit FileTransfers(QObject *parent = nullptr);
    ~FileTransfers() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int active() const;
    int troubled() const;
    QString summary() const;
    QString detail() const;
    double progress() const;
    int onlyShown() const;
    int onlyStuck() const;
    QString onlyStuckWord() const;
    bool clearable() const;

    int download(const QString &uuid, const QList<RemotePick> &picks, const QString &folder);
    int fetch(const QString &uuid, const RemotePick &pick, const QString &folder);
    int upload(const QString &uuid, const QStringList &paths, const QString &folder);
    void setStreaming(bool streaming);
    void halt();

    Q_INVOKABLE void cancel(int id);
    Q_INVOKABLE void retry(int id);
    Q_INVOKABLE void dismiss(int id);
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE void showInFolder(int id);

signals:
    void changed();
    void sent(const QString &uuid, const QString &folder);
    void fetched(int id, const QString &path, const QString &problem);
    void fetching(int id, double progress);

private:
    struct Row
    {
        BatchView view;
        double speed = 0;
        qint64 seenWire = 0;
        qint64 seenAt = 0;
        qint64 startedAt = 0;
    };

    void tick();
    void save();
    QString words(const Row &row) const;
    static double part(const BatchView &view);
    int find(int id) const;

    std::unique_ptr<FileEngine> m_Engine;
    QList<Row> m_Rows;
    QTimer m_Timer;
    QElapsedTimer m_Clock;
    qint64 m_SavedAt = 0;
    int m_Ticks = 0;
    bool m_Unsaved = false;
};
