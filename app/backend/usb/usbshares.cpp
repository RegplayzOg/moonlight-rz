#include "usbshares.h"

#include <QSettings>

#include <algorithm>
#include <chrono>
#include <poll.h>

static constexpr int LOOK_EVERY_MS = 5000;
static constexpr int BLIND_LOOK_MS = 1500;
static constexpr int SETTLE_MS = 150;
static constexpr int ASK_EVERY_MS = 4000;
static constexpr int STATUS_LIMIT_MS = 7000;
static constexpr int QUICK_RETURN_MS = 15000;
static constexpr int PHONE_RETURN_MS = 300000;

static const QString ALWAYS = QStringLiteral("usb/always");
static const QString LENT = QStringLiteral("usb/lent");

static int64_t now()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

UsbShares *UsbShares::get()
{
    static UsbShares *all = new UsbShares;
    return all;
}

UsbShares::UsbShares(QObject *parent)
    : QObject(parent)
{
}

UsbShares::~UsbShares()
{
    halt(0);
}

QString UsbShares::keyOf(const UsbFound &found)
{
    return QString::fromStdString(found.vendor + ':' + (found.serial.empty() ? found.product : found.serial)).replace(QLatin1Char('|'), QLatin1Char('_'));
}

static QString alwaysEntry(const QString &uuid, const QString &key)
{
    return uuid + QLatin1Char('|') + key;
}

static QString lentEntry(const UsbFound &found)
{
    return QString::fromStdString(found.port + '|' + found.vendor + '|' + found.product + '|' + found.serial);
}

void UsbShares::start(std::unique_ptr<UsbHands> hands, const UsbShare::Pace &pace)
{
    if (m_Eyes.joinable()) {
        return;
    }
    m_Hands = std::move(hands);
    m_Pace = pace;
    const QStringList always = QSettings().value(ALWAYS).toStringList();
    m_Always = QSet<QString>(always.begin(), always.end());
    m_Eyes = std::thread([this]() {
        UsbWatch watch;
        tend();
        for (;;) {
            pollfd waits[3] = { { m_Quit.handle(), POLLIN, 0 }, { m_Wake.handle(), POLLIN, 0 }, { watch.handle(), POLLIN, 0 } };
            poll(waits, 3, watch.handle() < 0 ? BLIND_LOOK_MS : LOOK_EVERY_MS);
            if (m_Quit.rung()) {
                return;
            }
            m_Wake.clear();
            if (waits[2].revents && !watch.drain() && !waits[1].revents) {
                continue;
            }
            if (waits[2].revents && m_Quit.wait(SETTLE_MS)) {
                return;
            }
            watch.drain();
            tend();
        }
    });
    m_Asker = std::thread([this]() { askPcs(); });
}

void UsbShares::halt(int patience)
{
    if (!m_Eyes.joinable()) {
        return;
    }
    std::map<std::string, SharePtr> shares;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        m_Halting = true;
        shares = m_Shares;
    }
    for (auto &one : shares) {
        one.second->giveBack(patience <= 0);
    }
    UsbBell pause;
    for (int64_t until = now() + patience; now() < until; pause.wait(25)) {
        bool all = std::all_of(shares.begin(), shares.end(), [](const auto &one) {
            UsbShare::View view = one.second->view();
            return view.phase == UsbShare::Over || (view.phase == UsbShare::Ready && view.trouble != UsbTrouble::None);
        });
        if (all) {
            break;
        }
    }
    for (auto &one : shares) {
        one.second->stop();
    }
    m_Quit.ring();
    m_Eyes.join();
    m_Asker.join();
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        shares.swap(m_Shares);
    }
    shares.clear();
    QSettings().remove(LENT);
}

void UsbShares::lookAgain()
{
    m_Wake.ring();
}

void UsbShares::tell(const QString &text)
{
    if (!m_Stream.isEmpty()) {
        emit noticed(text);
    }
}

void UsbShares::saveLent()
{
    QStringList lent;
    for (const auto &one : m_Shares) {
        lent << lentEntry(one.second->found());
    }
    QSettings().setValue(LENT, lent);
}

void UsbShares::begin(const UsbFound &found, const QString &uuid, bool patient)
{
    if (m_Halting) {
        return;
    }
    m_Problems.erase(found.port);
    m_Wants.erase(found.port);
    m_Said[found.port] = Said();
    m_Shares[found.port] = std::make_shared<UsbShare>(*m_Hands, found, uuid, patient, m_Pace, [this]() { m_Wake.ring(); });
    saveLent();
}

bool UsbShares::comesBack(const Want &want, const UsbFound &found)
{
    if (found.node == want.found.node) {
        return false;
    }
    int64_t age = now() - want.since;
    bool sameOne = !found.serial.empty() && found.serial == want.found.serial && found.vendor == want.found.vendor;
    if (want.found.kind == UsbFound::Phone && found.kind == UsbFound::Phone) {
        return age < (sameOne ? PHONE_RETURN_MS : QUICK_RETURN_MS);
    }
    return age < QUICK_RETURN_MS && found.kind == want.found.kind && found.vendor == want.found.vendor && found.product == want.found.product
            && found.serial == want.found.serial;
}

void UsbShares::arrive(const UsbFound &found, bool first)
{
    QString port = QString::fromStdString(found.port);
    m_Problems.erase(found.port);
    m_Resting.remove(port);
    if (found.kind != UsbFound::Other) {
        m_Order.erase(std::remove(m_Order.begin(), m_Order.end(), found.port), m_Order.end());
        m_Order.push_back(found.port);
    }

    auto want = m_Wants.find(found.port);
    if (want != m_Wants.end() && comesBack(want->second, found)) {
        want->second.since = now();
        if (!found.charging && !found.tethering) {
            return;
        }
    }
    if (!first && found.kind != UsbFound::Other && !m_Stream.isEmpty() && !found.tethering) {
        Pc pc = m_Pcs.value(m_Stream);
        bool automatic = m_Always.contains(alwaysEntry(m_Stream, keyOf(found)));
        if (!automatic && !(pc.known && pc.trouble == UsbTrouble::OldPc)) {
            tell(UsbWords::pluggedIn(QString::fromStdString(found.name), found.charging));
        }
    }
}

void UsbShares::speak(const UsbShare &share, Said &said)
{
    UsbShare::View view = share.view();
    if (view.phase == said.phase && view.trouble == said.trouble) {
        return;
    }
    QString name = QString::fromStdString(share.found().name);
    bool mine = share.uuid() == m_Stream;
    if (mine && view.phase == UsbShare::Ready && !said.ready) {
        tell(UsbWords::nowThere(name));
    }
    else if (mine && view.phase == UsbShare::Ready && view.trouble != UsbTrouble::None) {
        tell(UsbWords::title(view.trouble, m_StreamName) + QLatin1Char('\n') + UsbWords::text(view.trouble, name, m_StreamName, view.users));
    }
    else if (mine && view.phase == UsbShare::Over && view.ending == UsbShare::Failed) {
        tell(UsbWords::title(view.trouble, m_StreamName) + QLatin1Char('\n') + UsbWords::text(view.trouble, name, m_StreamName, view.users));
    }
    else if (mine && view.phase == UsbShare::Over && view.ending == UsbShare::Given && said.ready) {
        tell(UsbWords::backHere(name));
    }
    said.phase = view.phase;
    said.trouble = view.trouble;
    said.ready |= view.phase == UsbShare::Ready;
}

void UsbShares::reap(std::vector<SharePtr> &finished)
{
    for (auto one = m_Shares.begin(); one != m_Shares.end();) {
        SharePtr share = one->second;
        const UsbFound &found = share->found();
        UsbShare::View view = share->view();
        speak(*share, m_Said[one->first]);
        if (view.phase != UsbShare::Over) {
            if (!m_Hands->present(found)) {
                share->vanish();
            }
            ++one;
            continue;
        }

        if (view.ending == UsbShare::Unplugged && !share->returning()) {
            m_Wants[found.port] = { found, share->uuid(), share->patient(), now() };
        }
        else {
            m_Resting.insert(QString::fromStdString(found.port));
        }
        if (view.trouble != UsbTrouble::None) {
            m_Problems[found.port] = { view.trouble, view.users, share->uuid() };
        }
        finished.push_back(share);
        m_Said.erase(one->first);
        one = m_Shares.erase(one);
    }
}

void UsbShares::tend()
{
    std::vector<UsbFound> found = m_Hands->look();
    std::vector<SharePtr> finished;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        reap(finished);
    }
    bool ended = !finished.empty();
    finished.clear();
    if (ended) {
        found = m_Hands->look();
    }

    std::vector<UsbFound> recover;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        bool first = !m_Looked;
        m_Looked = true;

        for (auto one = m_Seen.begin(); one != m_Seen.end();) {
            bool there = std::any_of(found.begin(), found.end(), [&](const UsbFound &other) { return other.port == one->first && other.node == one->second; });
            UsbFound old;
            old.port = one->first;
            old.node = one->second;
            if (there || m_Hands->present(old)) {
                ++one;
                continue;
            }
            m_Resting.remove(QString::fromStdString(one->first));
            m_Problems.erase(one->first);
            m_Next.erase(one->first);
            m_Order.erase(std::remove(m_Order.begin(), m_Order.end(), one->first), m_Order.end());
            one = m_Seen.erase(one);
        }

        if (first) {
            const QStringList lent = QSettings().value(LENT).toStringList();
            for (const UsbFound &one : found) {
                if (one.allowed && lent.contains(lentEntry(one))) {
                    recover.push_back(one);
                }
            }
        }
        for (const UsbFound &one : found) {
            auto seen = m_Seen.find(one.port);
            if ((seen == m_Seen.end() || seen->second != one.node) && !m_Shares.count(one.port)) {
                m_Seen[one.port] = one.node;
                arrive(one, first);
            }
        }
        for (const UsbFound &one : found) {
            if (m_Halting || m_Shares.count(one.port)) {
                continue;
            }
            QString port = QString::fromStdString(one.port);
            auto next = m_Next.find(one.port);
            if (next != m_Next.end()) {
                QString uuid = next->second;
                m_Next.erase(next);
                begin(one, uuid, m_Always.contains(alwaysEntry(uuid, keyOf(one))));
                continue;
            }
            if (m_Resting.contains(port) || one.charging || one.tethering || one.live || !one.allowed) {
                continue;
            }
            auto want = m_Wants.find(one.port);
            if (want != m_Wants.end() && comesBack(want->second, one)) {
                Want again = want->second;
                begin(one, again.uuid, again.patient);
                continue;
            }
            QString entry = QLatin1Char('|') + keyOf(one);
            auto always = std::find_if(m_Always.begin(), m_Always.end(), [&](const QString &all) { return all.endsWith(entry); });
            if (always != m_Always.end()) {
                begin(one, always->chopped(entry.size()), true);
            }
        }
        if (ended) {
            saveLent();
        }
        for (const auto &share : m_Shares) {
            if (std::none_of(found.begin(), found.end(), [&](const UsbFound &one) { return one.port == share.first; })) {
                found.push_back(share.second->found());
            }
        }
        m_Found = std::move(found);
    }
    for (const UsbFound &one : recover) {
        m_Hands->reconnect(one);
    }
    emit changed();
}

void UsbShares::askPcs()
{
    for (;;) {
        QStringList uuids;
        {
            std::lock_guard<std::mutex> lock(m_Lock);
            uuids = m_Watched.keys();
        }
        for (const QString &uuid : uuids) {
            UsbTls pipe(m_Quit);
            UsbAnswer answer;
            UsbTls::Fault fault = pipe.ask(m_Hands->route(uuid), "GET", "/usb/status", {}, answer, STATUS_LIMIT_MS);
            if (fault == UsbTls::Stopped) {
                return;
            }
            Pc pc;
            pc.known = true;
            pc.trouble = UsbShare::readStatus(fault, answer);
            bool different;
            {
                std::lock_guard<std::mutex> lock(m_Lock);
                Pc &old = m_Pcs[uuid];
                different = old.known != pc.known || old.trouble != pc.trouble;
                old = pc;
            }
            if (different) {
                emit changed();
            }
        }
        pollfd waits[2] = { { m_Quit.handle(), POLLIN, 0 }, { m_AskNow.handle(), POLLIN, 0 } };
        poll(waits, 2, uuids.isEmpty() ? -1 : ASK_EVERY_MS);
        m_AskNow.clear();
        if (m_Quit.rung()) {
            return;
        }
    }
}

QList<UsbShares::Device> UsbShares::devices() const
{
    std::lock_guard<std::mutex> lock(m_Lock);
    QList<Device> all;
    for (const UsbFound &one : m_Found) {
        Device device;
        device.found = one;
        auto share = m_Shares.find(one.port);
        if (share != m_Shares.end()) {
            device.found = share->second->found();
            device.shared = true;
            device.uuid = share->second->uuid();
            device.view = share->second->view();
            device.trouble = device.view.trouble;
            device.users = device.view.users;
            device.troubleUuid = device.uuid;
        }
        else {
            auto problem = m_Problems.find(one.port);
            if (problem != m_Problems.end()) {
                device.trouble = problem->second.trouble;
                device.users = problem->second.users;
                device.troubleUuid = problem->second.uuid;
            }
        }
        device.key = keyOf(device.found);
        all.push_back(device);
    }
    return all;
}

bool UsbShares::looked() const
{
    std::lock_guard<std::mutex> lock(m_Lock);
    return m_Looked;
}

UsbShares::Pc UsbShares::pc(const QString &uuid) const
{
    std::lock_guard<std::mutex> lock(m_Lock);
    return m_Pcs.value(uuid);
}

bool UsbShares::always(const QString &uuid, const QString &key) const
{
    std::lock_guard<std::mutex> lock(m_Lock);
    return m_Always.contains(alwaysEntry(uuid, key));
}

static bool onPc(const UsbShare &share, const QString &uuid)
{
    UsbShare::Phase phase = share.view().phase;
    return (phase == UsbShare::Ready || phase == UsbShare::Ejecting) && (uuid.isEmpty() || share.uuid() == uuid);
}

QStringList UsbShares::onPcs(const QString &uuid) const
{
    std::lock_guard<std::mutex> lock(m_Lock);
    QStringList names;
    for (const auto &one : m_Shares) {
        if (onPc(*one.second, uuid)) {
            names << QString::fromStdString(one.second->found().name);
        }
    }
    return names;
}

void UsbShares::use(const QString &port, const QString &uuid)
{
    std::lock_guard<std::mutex> lock(m_Lock);
    if (m_Halting) {
        return;
    }
    std::string one = port.toStdString();
    m_Resting.remove(port);
    m_Problems.erase(one);
    m_Next[one] = uuid;
    auto share = m_Shares.find(one);
    if (share != m_Shares.end()) {
        UsbShare::Phase phase = share->second->view().phase;
        if (phase != UsbShare::Waiting && phase != UsbShare::Over) {
            m_Next.erase(one);
            return;
        }
        share->second->stop();
    }
    m_Wake.ring();
}

void UsbShares::giveBack(const QString &port, bool force)
{
    SharePtr share;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        m_Next.erase(port.toStdString());
        m_Wants.erase(port.toStdString());
        m_Resting.insert(port);
        auto found = m_Shares.find(port.toStdString());
        if (found != m_Shares.end()) {
            share = found->second;
        }
    }
    if (share) {
        share->giveBack(force);
    }
    m_Wake.ring();
}

void UsbShares::giveBackFrom(const QString &uuid)
{
    QStringList ports;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        for (const auto &one : m_Shares) {
            if (onPc(*one.second, uuid)) {
                ports << QString::fromStdString(one.first);
            }
        }
    }
    for (const QString &port : std::as_const(ports)) {
        giveBack(port, false);
    }
}

void UsbShares::setAlways(const QString &port, const QString &uuid, bool on)
{
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        auto found = std::find_if(m_Found.begin(), m_Found.end(), [&](const UsbFound &one) { return one.port == port.toStdString(); });
        if (found == m_Found.end()) {
            return;
        }
        auto shared = m_Shares.find(found->port);
        QString entry = QLatin1Char('|') + keyOf(shared == m_Shares.end() ? *found : shared->second->found());
        QSet<QString> kept;
        for (const QString &one : std::as_const(m_Always)) {
            if (!one.endsWith(entry)) {
                kept.insert(one);
            }
        }
        if (on) {
            kept.insert(uuid + entry);
            m_Resting.remove(port);
        }
        else {
            auto share = m_Shares.find(port.toStdString());
            if (share != m_Shares.end() && share->second->view().phase == UsbShare::Waiting) {
                share->second->stop();
            }
        }
        m_Always = kept;
        QSettings().setValue(ALWAYS, QStringList(m_Always.begin(), m_Always.end()));
    }
    m_Wake.ring();
}

void UsbShares::watch(const QString &uuid)
{
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        m_Watched[uuid]++;
    }
    m_AskNow.ring();
}

void UsbShares::unwatch(const QString &uuid)
{
    std::lock_guard<std::mutex> lock(m_Lock);
    if (--m_Watched[uuid] <= 0) {
        m_Watched.remove(uuid);
        m_Pcs.remove(uuid);
    }
}

void UsbShares::wake(const QString &uuid)
{
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        for (const auto &one : m_Shares) {
            if (one.second->uuid() == uuid) {
                one.second->hurry();
            }
        }
    }
    m_AskNow.ring();
}

void UsbShares::forget(const QString &uuid)
{
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        QSet<QString> kept;
        for (const QString &one : std::as_const(m_Always)) {
            if (!one.startsWith(uuid + QLatin1Char('|'))) {
                kept.insert(one);
            }
        }
        if (kept != m_Always) {
            m_Always = kept;
            QSettings().setValue(ALWAYS, QStringList(m_Always.begin(), m_Always.end()));
        }
        for (const auto &one : m_Shares) {
            if (one.second->uuid() == uuid) {
                one.second->stop();
            }
        }
    }
    m_Wake.ring();
}

void UsbShares::setStream(const QString &uuid, const QString &name)
{
    QString before;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        before = m_Stream;
        m_Stream = uuid;
        m_StreamName = name;
    }
    if (!uuid.isEmpty()) {
        watch(uuid);
    }
    if (!before.isEmpty()) {
        unwatch(before);
    }
}

const UsbFound *UsbShares::candidate() const
{
    for (auto port = m_Order.rbegin(); port != m_Order.rend(); ++port) {
        auto found = std::find_if(m_Found.begin(), m_Found.end(), [&](const UsbFound &one) { return one.port == *port; });
        if (found != m_Found.end()) {
            return &*found;
        }
    }
    return nullptr;
}

void UsbShares::pressShortcut()
{
    QString port;
    QString uuid;
    bool back = false;
    {
        std::lock_guard<std::mutex> lock(m_Lock);
        const UsbFound *found = candidate();
        if (!found) {
            tell(UsbWords::nothingHere());
            return;
        }
        auto share = m_Shares.find(found->port);
        QString name = QString::fromStdString(share == m_Shares.end() ? found->name : share->second->found().name);
        port = QString::fromStdString(found->port);
        uuid = m_Stream;
        if (share != m_Shares.end()) {
            UsbShare::Phase phase = share->second->view().phase;
            if (phase == UsbShare::Starting || phase == UsbShare::Ejecting) {
                tell(phase == UsbShare::Starting ? UsbWords::gettingReady(name) : UsbWords::givingBack(name));
                return;
            }
            back = phase == UsbShare::Ready;
            tell(!back ? UsbWords::gettingReady(name) : share->second->found().kind == UsbFound::Storage ? UsbWords::givingBack(name) : UsbWords::backHere(name));
        }
        else if (found->charging) {
            tell(UsbWords::pluggedIn(name, true));
            return;
        }
        else if (found->tethering) {
            tell(UsbWords::tethering(name));
            return;
        }
        else if (!found->allowed) {
            tell(UsbWords::title(UsbTrouble::NoAccess, m_StreamName) + QLatin1Char('\n') + UsbWords::text(UsbTrouble::NoAccess, name, m_StreamName, {}));
            return;
        }
        else {
            tell(UsbWords::gettingReady(name));
        }
    }
    if (back) {
        giveBack(port, false);
    }
    else if (!uuid.isEmpty()) {
        use(port, uuid);
    }
}
