#pragma once

#include "filelinks.h"

#include <QObject>
#include <QStringDecoder>

class FileText : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text NOTIFY textChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool more READ more NOTIFY changed)
    Q_PROPERTY(bool full READ full NOTIFY changed)
    Q_PROPERTY(QString shown READ shown NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    static constexpr qint64 STEP = 256 * 1024;
    static constexpr qint64 MOST = 4 * 1024 * 1024;

    explicit FileText(QObject *parent = nullptr);
    ~FileText() override;

    QString text() const { return m_Text; }
    bool busy() const { return m_Loading != nullptr; }
    bool more() const { return m_At < m_Size && m_At < MOST; }
    bool full() const { return m_At >= MOST && m_At < m_Size; }
    QString shown() const;
    QString problem() const { return m_Problem; }

    Q_INVOKABLE void load(const QString &uuid, const QString &path, double size);
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void copy(const QString &text) const;

signals:
    void textChanged();
    void added(const QString &text);
    void changed();

private:
    void take(const QByteArray &data);

    QString m_Uuid;
    QString m_Path;
    qint64 m_Size = 0;
    qint64 m_At = 0;
    QByteArray m_Etag;
    QString m_Text;
    QString m_Problem;
    QStringDecoder m_Decoder;
    bool m_Known = false;
    FileTokenPtr m_Loading;
};
