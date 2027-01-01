#include "usbshare.h"

#include "usbengine.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cerrno>
#include <chrono>
#include <poll.h>

static constexpr int STATUS_LIMIT_MS = 7000;
static constexpr int ATTACH_LIMIT_MS = 15000;
static constexpr int EJECT_LIMIT_MS = 30000;
static constexpr int MOST_REFUSALS = 3;
static constexpr int DISK_LOOK_MS = 25;

static int64_t now()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

static QJsonObject readObject(const UsbAnswer &answer)
{
    return QJsonDocument::fromJson(QByteArray::fromStdString(answer.body)).object();
}

UsbShare::UsbShare(UsbHands &hands, const UsbFound &found, const QString &uuid, bool patient, const Pace &pace, std::function<void()> told)
    : m_Hands(hands)
    , m_Found(found)
    , m_Uuid(uuid)
    , m_Patient(patient)
    , m_Pace(pace)
    , m_Told(std::move(told))
    , m_Thread([this]() { run(); })
{
}

UsbShare::~UsbShare()
{
    stop();
    m_Thread.join();
    if (m_Ejector.joinable()) {
        m_Ejector.join();
    }
}

UsbShare::View UsbShare::view() const
{
    std::lock_guard<std::mutex> lock(m_Lock);
    return m_View;
}

void UsbShare::change(const std::function<void(View &)> &how)
{
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        how(m_View);
    }
    m_Told();
}

void UsbShare::stop()
{
    m_Stop.ring();
}

void UsbShare::vanish()
{
    m_Vanished = true;
    stop();
}

void UsbShare::hurry()
{
    m_Hurry.ring();
}

UsbTrouble UsbShare::readStatus(UsbTls::Fault fault, const UsbAnswer &answer)
{
    if (fault == UsbTls::WrongPc) {
        return UsbTrouble::WrongPc;
    }
    if (fault != UsbTls::Fine || answer.status >= 500) {
        return UsbTrouble::Unreachable;
    }
    if (answer.status == 401 || answer.body.find("status_code=\"401\"") != std::string::npos) {
        return UsbTrouble::NotPaired;
    }
    if (answer.status == 403) {
        return UsbTrouble::NotAllowed;
    }
    QJsonObject all = readObject(answer);
    if (answer.status != 200 || all.value(QLatin1String("version")).toInt() < 1) {
        return UsbTrouble::OldPc;
    }
    if (!all.value(QLatin1String("allowed")).toBool()) {
        return UsbTrouble::NotAllowed;
    }
    QString driver = all.value(QLatin1String("driver")).toString();
    return driver == QLatin1String("ready") ? UsbTrouble::None
           : driver == QLatin1String("missing") ? UsbTrouble::DriverMissing : UsbTrouble::DriverBroken;
}

void UsbShare::run()
{
    for (;;) {
        Step step = m_Stop.rung() ? Done : turn();
        if (step == Done || m_Stop.rung()) {
            break;
        }
        int64_t lost = m_LostSince == 0 ? 0 : now() - m_LostSince;
        if (lost > m_Pace.holdFor) {
            letGo();
        }
        int pause = step == Later || !m_Port ? m_Pace.idleWait : lost < m_Pace.longAfter ? m_Pace.shortWait : m_Pace.longWait;
        pollfd waits[2] = { { m_Stop.handle(), POLLIN, 0 }, { m_Hurry.handle(), POLLIN, 0 } };
        poll(waits, 2, pause);
        m_Hurry.clear();
    }
    if (view().phase != Over) {
        over(Given);
    }
}

UsbShare::Step UsbShare::over(Ending ending, UsbTrouble trouble, const QStringList &users)
{
    letGo();
    bool gone = m_Vanished;
    change([&](View &view) {
        view.phase = Over;
        view.ending = gone ? Unplugged : ending;
        view.trouble = gone ? UsbTrouble::None : trouble;
        view.users = users;
    });
    return Done;
}

UsbShare::Step UsbShare::fail(UsbTrouble trouble, const QStringList &users)
{
    static const QList<UsbTrouble> lasting { UsbTrouble::NoAccess, UsbTrouble::Refused, UsbTrouble::DeviceTrouble, UsbTrouble::WrongPc };
    bool keep = (m_Patient && !lasting.contains(trouble)) || (view().wasReady && trouble == UsbTrouble::Unreachable);
    if (!keep) {
        return over(Failed, trouble, users);
    }
    if (m_LostSince == 0) {
        m_LostSince = now();
    }
    if (trouble != UsbTrouble::Unreachable) {
        letGo();
    }
    change([&](View &view) {
        view.phase = Waiting;
        view.trouble = trouble;
        view.users = users;
    });
    return trouble == UsbTrouble::Unreachable ? Again : Later;
}

void UsbShare::letGo()
{
    if (m_Port) {
        m_Hands.giveBack(std::move(m_Port), m_Found);
        m_Port.reset();
    }
}

std::string UsbShare::target() const
{
    static const char *const kinds[] = { "storage", "phone", "other" };
    std::string text = "/usb/attach?busid=" + UsbTls::escape(m_Found.port) + "&name=" + UsbTls::escape(m_Found.name) + "&kind=" + kinds[m_Found.kind];
    if (m_Chunk > 0 && m_Found.vendor.size() == 4 && m_Found.product.size() == 4) {
        text += "&vendor=" + UsbTls::escape(m_Found.vendor) + "&product=" + UsbTls::escape(m_Found.product) + "&chunk=" + std::to_string(m_Chunk);
    }
    return text;
}

UsbShare::Step UsbShare::obtain()
{
    if (m_Found.kind == UsbFound::Storage && m_Chunk == 0) {
        int64_t until = now() + m_Pace.diskWait;
        while (!m_Hands.chunk(m_Found, m_Chunk) && now() < until) {
            if (m_Stop.wait(DISK_LOOK_MS)) {
                return Done;
            }
        }
    }
    QStringList users;
    UsbRelease::Result released = m_Hands.release(m_Found, m_Stop, users);
    if (released == UsbRelease::Stopped) {
        return Done;
    }
    if (released != UsbRelease::Free) {
        return fail(released == UsbRelease::Locked ? UsbTrouble::MountedBySystem : UsbTrouble::InUseHere, users);
    }
    int fault = 0;
    m_Port = m_Hands.take(m_Found, fault, users);
    if (m_Port) {
        return Again;
    }
    if (fault == -ENODEV || fault == -ENOENT || fault == -ENXIO) {
        return over(Unplugged);
    }
    return fail(fault == -EACCES || fault == -EPERM ? UsbTrouble::NoAccess : fault == -EBUSY ? UsbTrouble::InUseHere : UsbTrouble::DeviceTrouble, users);
}

UsbShare::Step UsbShare::turn()
{
    UsbTls pipe(m_Stop);
    UsbAnswer answer;
    UsbRoute route = m_Hands.route(m_Uuid);
    UsbTls::Fault fault = pipe.ask(route, "GET", "/usb/status", {}, answer, STATUS_LIMIT_MS);
    if (fault == UsbTls::Stopped) {
        return Done;
    }
    UsbTrouble trouble = readStatus(fault, answer);
    if (trouble != UsbTrouble::None) {
        return fail(trouble);
    }
    if (!m_Port) {
        Step step = obtain();
        if (!m_Port) {
            return step;
        }
    }

    fault = pipe.ask(route, "GET", target(), { { "Connection", "Upgrade" }, { "Upgrade", "rz-usb" } }, answer, ATTACH_LIMIT_MS);
    if (fault == UsbTls::Stopped) {
        return Done;
    }
    if (fault == UsbTls::Fine && answer.status == 101) {
        std::string id = answer.field("x-usb-id");
        {
            std::lock_guard<std::mutex> lock(m_Lock);
            m_Id = id;
            m_Leaving = false;
        }
        return connected(pipe, id);
    }
    if (fault == UsbTls::WrongPc) {
        return fail(UsbTrouble::WrongPc);
    }

    QString code = fault == UsbTls::Fine ? readObject(answer).value(QLatin1String("error")).toString() : QString();
    if (code == QLatin1String("already_connected")) {
        if (m_StaleSince == 0) {
            m_StaleSince = now();
        }
        return now() - m_StaleSince < m_Pace.staleFor ? Again : fail(UsbTrouble::AlreadyThere);
    }
    m_StaleSince = 0;
    if (code == QLatin1String("not_allowed")) {
        return fail(UsbTrouble::NotAllowed);
    }
    if (code == QLatin1String("too_many")) {
        return fail(UsbTrouble::TooMany);
    }
    if (code == QLatin1String("driver_missing")) {
        return fail(UsbTrouble::DriverMissing);
    }
    if (code == QLatin1String("driver_broken")) {
        return fail(UsbTrouble::DriverBroken);
    }
    if (fault != UsbTls::Fine || answer.status >= 500) {
        return fail(UsbTrouble::Unreachable);
    }
    return fail(answer.status == 404 ? UsbTrouble::OldPc : UsbTrouble::Refused);
}

UsbShare::Step UsbShare::connected(UsbTls &pipe, const std::string &id)
{
    bool started = false;
    UsbEngine engine(*m_Port, pipe, m_Stop, m_Found.port);
    engine.setGreetingLimit(m_Pace.greeting);
    engine.onStarted([&]() {
        started = true;
        m_LostSince = 0;
        m_StaleSince = 0;
        change([](View &view) {
            view.phase = Ready;
            view.trouble = UsbTrouble::None;
            view.users.clear();
            view.wasReady = true;
        });
    });
    UsbEngine::End end = engine.run();

    bool leaving;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        leaving = m_Leaving;
        m_Id.clear();
    }
    if (end == UsbEngine::Stopped || (end == UsbEngine::PeerLeft && leaving)) {
        return over(Given);
    }
    if (end == UsbEngine::DeviceLeft) {
        return over(Unplugged);
    }
    if (!engine.settled() || end == UsbEngine::Broken) {
        return over(Failed, UsbTrouble::DeviceTrouble);
    }
    if (end == UsbEngine::PeerSilent) {
        return over(Failed, UsbTrouble::TimedOut);
    }
    if (end == UsbEngine::PeerWrong) {
        return ++m_Refusals >= MOST_REFUSALS ? over(Failed, UsbTrouble::Refused) : Again;
    }
    return ended(pipe, id, started);
}

UsbShare::Step UsbShare::ended(UsbTls &pipe, const std::string &id, bool started)
{
    if (started) {
        m_Refusals = 0;
        m_LostSince = now();
        change([](View &view) { view.phase = Waiting; });
    }
    if (started && !pipe.closedByPeer()) {
        return Again;
    }
    if (started && m_Stop.wait(m_Pace.settle)) {
        return Done;
    }

    UsbTls other(m_Stop);
    UsbAnswer answer;
    UsbTls::Fault fault = other.ask(m_Hands.route(m_Uuid), "GET", "/usb/status", {}, answer, STATUS_LIMIT_MS);
    if (fault == UsbTls::Stopped) {
        return Done;
    }
    if (fault == UsbTls::Fine) {
        const QJsonArray devices = readObject(answer).value(QLatin1String("devices")).toArray();
        for (const QJsonValue &one : devices) {
            QJsonObject device = one.toObject();
            if (device.value(QLatin1String("id")).toString().toStdString() == id && device.value(QLatin1String("state")).toString() == QLatin1String("failed")) {
                bool late = device.value(QLatin1String("error")).toString() == QLatin1String("timed_out");
                return over(Failed, late ? UsbTrouble::TimedOut : UsbTrouble::DriverFailed);
            }
        }
        if (started && readStatus(fault, answer) == UsbTrouble::None) {
            return over(Given, UsbTrouble::LetGo);
        }
    }
    return started || ++m_Refusals < MOST_REFUSALS ? Again : over(Failed, UsbTrouble::Refused);
}

void UsbShare::giveBack(bool force)
{
    std::string id;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        if (m_View.phase == Over || (m_View.phase == Ejecting && !force)) {
            return;
        }
        m_Returning = true;
        if (!force && m_Found.kind == UsbFound::Storage && m_View.phase == Ready) {
            id = m_Id;
        }
        if (!id.empty()) {
            m_View.phase = Ejecting;
            m_View.trouble = UsbTrouble::None;
            m_Leaving = true;
        }
    }
    if (id.empty()) {
        stop();
        return;
    }
    if (m_Ejector.joinable()) {
        m_Ejector.join();
    }
    m_Ejector = std::thread([this, id]() { eject(id); });
    m_Told();
}

void UsbShare::eject(const std::string &id)
{
    UsbTls pipe(m_Stop);
    UsbAnswer answer;
    UsbTls::Fault fault = pipe.ask(m_Hands.route(m_Uuid), "POST", "/usb/eject?id=" + UsbTls::escape(id), {}, answer, EJECT_LIMIT_MS);
    if (fault == UsbTls::Stopped) {
        return;
    }
    if (fault == UsbTls::Fine && (answer.status == 200 || answer.status == 404)) {
        m_Stop.wait(m_Pace.closeWait);
        stop();
        return;
    }
    change([&](View &view) {
        m_Leaving = false;
        if (view.phase == Ejecting) {
            m_Returning = false;
            view.phase = Ready;
            view.trouble = fault != UsbTls::Fine ? UsbTrouble::EjectUnreachable
                           : answer.status == 409 ? UsbTrouble::OpenInWindows : UsbTrouble::EjectFailed;
        }
    });
}
