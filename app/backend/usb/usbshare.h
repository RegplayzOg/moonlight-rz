#pragma once

#include "usbhands.h"
#include "usbwords.h"

#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

class UsbShare
{
public:
    enum Phase
    {
        Starting,
        Ready,
        Ejecting,
        Waiting,
        Over,
    };

    enum Ending
    {
        Given,
        Unplugged,
        Failed,
    };

    struct View
    {
        Phase phase = Starting;
        Ending ending = Given;
        UsbTrouble trouble = UsbTrouble::None;
        QStringList users;
        bool wasReady = false;
    };

    struct Pace
    {
        int shortWait = 1000;
        int longWait = 5000;
        int idleWait = 30000;
        int longAfter = 30000;
        int holdFor = 180000;
        int staleFor = 60000;
        int settle = 2000;
        int closeWait = 5000;
        int greeting = 45000;
        int diskWait = 4000;
    };

    UsbShare(UsbHands &hands, const UsbFound &found, const QString &uuid, bool patient, const Pace &pace, std::function<void()> told);
    ~UsbShare();

    UsbShare(const UsbShare &) = delete;
    UsbShare &operator=(const UsbShare &) = delete;

    void giveBack(bool force);
    void stop();
    void vanish();
    void hurry();

    View view() const;
    const UsbFound &found() const { return m_Found; }
    const QString &uuid() const { return m_Uuid; }
    bool patient() const { return m_Patient; }
    bool returning() const { return m_Returning; }

    static UsbTrouble readStatus(UsbTls::Fault fault, const UsbAnswer &answer);

private:
    enum Step
    {
        Done,
        Again,
        Later,
    };

    void run();
    Step turn();
    Step obtain();
    std::string target() const;
    Step connected(UsbTls &pipe, const std::string &id);
    Step ended(UsbTls &pipe, const std::string &id, bool started);
    Step fail(UsbTrouble trouble, const QStringList &users = {});
    Step over(Ending ending, UsbTrouble trouble = UsbTrouble::None, const QStringList &users = {});
    void letGo();
    void eject(const std::string &id);
    void change(const std::function<void(View &)> &how);

    UsbHands &m_Hands;
    const UsbFound m_Found;
    const QString m_Uuid;
    const bool m_Patient;
    const Pace m_Pace;
    const std::function<void()> m_Told;

    UsbBell m_Stop;
    UsbBell m_Hurry;
    std::atomic_bool m_Vanished { false };
    std::atomic_bool m_Returning { false };
    mutable std::mutex m_Lock;
    View m_View;
    std::string m_Id;
    bool m_Leaving = false;
    std::thread m_Ejector;

    std::unique_ptr<UsbPort> m_Port;
    uint32_t m_Chunk = 0;
    int m_Refusals = 0;
    int64_t m_StaleSince = 0;
    int64_t m_LostSince = 0;

    std::thread m_Thread;
};
