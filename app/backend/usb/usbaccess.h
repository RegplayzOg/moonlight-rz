#pragma once

#include <QObject>
#include <QProcess>
#include <QString>

class UsbAccess : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)

public:
    static UsbAccess *get();
    ~UsbAccess() override;

    bool asking() const;
    QString problem() const { return m_Problem; }

    Q_INVOKABLE void allow();
    void allowOne(const QString &vendor, const QString &product);

    static QString ruleName();
    static QString rule();
    static QString oneRuleName(const QString &vendor, const QString &product);
    static QString oneRule(const QString &vendor, const QString &product);
    static QStringList command(const QString &name, const QString &text);

signals:
    void changed();
    void allowed();

private:
    explicit UsbAccess(QObject *parent);

    void run(const QString &name, const QString &text);
    void finish(const QString &problem);

    QProcess m_Tool;
    QString m_Problem;
};
