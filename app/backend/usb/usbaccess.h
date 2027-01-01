#pragma once

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QString>

class UsbAccess : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool asking READ asking NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(QString byHand READ byHand NOTIFY changed)

public:
    static UsbAccess *get();
    ~UsbAccess() override;

    bool busy() const;
    bool asking() const { return askingFor(ruleName()); }
    bool askingFor(const QString &name) const;
    QString problem() const { return problemFor(ruleName()); }
    QString problemFor(const QString &name) const { return m_Problems.value(name); }
    QString byHand() const;
    void keepOnly(const QSet<QString> &names);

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
    enum Outcome
    {
        Done,
        Dismissed,
        NoWindow,
        Refused,
        Broken,
        StillLocked,
    };

    explicit UsbAccess(QObject *parent);

    void run(const QString &name, const QString &text);
    void finish(Outcome outcome);
    static QString words(Outcome outcome, bool general);

    QProcess m_Tool;
    QString m_Name;
    QHash<QString, QString> m_Problems;
    bool m_ByHand = false;
};
