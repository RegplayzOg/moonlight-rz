#pragma once

#include <QHash>
#include <QObject>
#include <QUrl>
#include <QVariant>

class FileTransfers;

class FileOpener : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)

public:
    static constexpr qint64 LARGE = 300LL * 1024 * 1024;
    static constexpr int KEEP_DAYS = 2;

    explicit FileOpener(QObject *parent = nullptr);

    bool busy() const { return m_Open != 0; }
    QString name() const { return m_Name; }
    double progress() const { return m_Progress; }

    Q_INVOKABLE bool isLarge(double size) const;
    Q_INVOKABLE void open(const QString &uuid, const QVariantMap &item);
    Q_INVOKABLE void bring(const QString &uuid, const QVariantMap &item);
    Q_INVOKABLE void cancel();

    void watch(FileTransfers *transfers);
    static void cleanUp();

signals:
    void changed();
    void opened(const QString &name);
    void brought(const QString &path, const QUrl &url);
    void failed(const QString &code, const QVariantMap &item);

private:
    struct Fetch
    {
        QString key;
        QVariantMap item;
        bool open = false;
    };

    static QString folder();
    void request(const QString &uuid, const QVariantMap &item, bool open);
    void arrived(int id, const QString &path, const QString &problem);
    void launch(const QString &path, const QVariantMap &item);

    QHash<int, Fetch> m_Fetches;
    QHash<QString, QString> m_Here;
    int m_Open = 0;
    QString m_Name;
    double m_Progress = 0;
};
