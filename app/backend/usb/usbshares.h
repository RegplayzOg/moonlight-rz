#pragma once

#include "usbshare.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <map>
#include <memory>
#include <mutex>
#include <thread>

class UsbShares : public QObject
{
    Q_OBJECT

public:
    struct Device
    {
        UsbFound found;
        QString key;
        bool shared = false;
        QString uuid;
        UsbShare::View view;
        UsbTrouble trouble = UsbTrouble::None;
        QStringList users;
        QString troubleUuid;
    };

    struct Pc
    {
        bool known = false;
        UsbTrouble trouble = UsbTrouble::None;
    };

    static UsbShares *get();
    explicit UsbShares(QObject *parent = nullptr);
    ~UsbShares() override;

    void start(std::unique_ptr<UsbHands> hands, const UsbShare::Pace &pace = UsbShare::Pace());
    void halt(int patience);

    QList<Device> devices() const;
    bool looked() const;
    Pc pc(const QString &uuid) const;
    bool always(const QString &uuid, const QString &key) const;
    QStringList onPcs(const QString &uuid = QString()) const;

    void use(const QString &port, const QString &uuid);
    void giveBack(const QString &port, bool force);
    void giveBackFrom(const QString &uuid);
    void setAlways(const QString &port, const QString &uuid, bool on);
    void lookAgain();

    void watch(const QString &uuid);
    void unwatch(const QString &uuid);
    void wake(const QString &uuid);
    void forget(const QString &uuid);

    void setStream(const QString &uuid, const QString &name);
    void pressShortcut();

signals:
    void changed();
    void noticed(const QString &text);

private:
    struct Want
    {
        UsbFound found;
        QString uuid;
        bool patient = false;
        int64_t since = 0;
    };

    struct Problem
    {
        UsbTrouble trouble = UsbTrouble::None;
        QStringList users;
        QString uuid;
    };

    struct Said
    {
        UsbShare::Phase phase = UsbShare::Starting;
        UsbTrouble trouble = UsbTrouble::None;
        bool ready = false;
    };

    using SharePtr = std::shared_ptr<UsbShare>;

    void tend();
    void askPcs();
    void reap(std::vector<SharePtr> &finished);
    void arrive(const UsbFound &found, bool first);
    void begin(const UsbFound &found, const QString &uuid, bool patient);
    void speak(const UsbShare &share, Said &said);
    void tell(const QString &text);
    void saveLent();
    const UsbFound *candidate() const;

    static QString keyOf(const UsbFound &found);
    static bool comesBack(const Want &want, const UsbFound &found);

    std::unique_ptr<UsbHands> m_Hands;
    UsbShare::Pace m_Pace;
    UsbBell m_Wake;
    UsbBell m_AskNow;
    UsbBell m_Quit;
    std::thread m_Eyes;
    std::thread m_Asker;

    mutable std::mutex m_Lock;
    bool m_Halting = false;
    bool m_Looked = false;
    std::vector<UsbFound> m_Found;
    std::map<std::string, SharePtr> m_Shares;
    std::map<std::string, Said> m_Said;
    std::map<std::string, Problem> m_Problems;
    std::map<std::string, std::string> m_Seen;
    std::map<std::string, QString> m_Next;
    std::map<std::string, Want> m_Wants;
    std::vector<std::string> m_Order;
    QSet<QString> m_Resting;
    QSet<QString> m_Always;
    QHash<QString, int> m_Watched;
    QHash<QString, Pc> m_Pcs;
    QString m_Stream;
    QString m_StreamName;
};
