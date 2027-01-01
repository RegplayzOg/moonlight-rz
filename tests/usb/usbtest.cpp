#include "fakeport.h"
#include "usbaccess.h"
#include "usbdesk.h"
#include "usbhands.h"
#include "usbshares.h"

#include "filelinks.h"

#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdio>
#include <set>

static const QString PC = QStringLiteral("pc-one");
static const QString OTHER_PC = QStringLiteral("pc-two");
static constexpr int NO_DISK = -1;

static std::string contents(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().toStdString() : std::string();
}

class FakePc
{
public:
    bool start()
    {
        m_Process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_Process.start(qEnvironmentVariable("PYTHON", QStringLiteral("python3")), { QFINDTESTDATA("rzgs.py"), m_Folder.path() });
        QString line = next(QStringLiteral("port"));
        port = quint16(line.section(' ', 1, 1).toInt());
        return port != 0;
    }

    void stop()
    {
        m_Process.closeWriteChannel();
        if (!m_Process.waitForFinished(5000)) {
            m_Process.kill();
            m_Process.waitForFinished();
        }
    }

    void order(const QString &line)
    {
        m_Process.write(line.toUtf8() + '\n');
        next(QStringLiteral("done"));
    }

    QString next(const QString &start, int patience = 8000)
    {
        QElapsedTimer clock;
        clock.start();
        for (;;) {
            read();
            for (int i = 0; i < m_Lines.size(); i++) {
                if (m_Lines[i].startsWith(start)) {
                    return m_Lines.takeAt(i);
                }
            }
            if (clock.elapsed() > patience) {
                return {};
            }
            QTest::qWait(10);
        }
    }

    int count(const QString &start)
    {
        read();
        return int(std::count_if(m_Lines.begin(), m_Lines.end(), [&](const QString &line) { return line.startsWith(start); }));
    }

    void clear()
    {
        read();
        m_Lines.clear();
    }

    std::string file(const char *name) const { return contents(m_Folder.filePath(QString::fromLatin1(name))); }

    quint16 port = 0;

private:
    void read()
    {
        m_Process.waitForReadyRead(1);
        while (m_Process.canReadLine()) {
            m_Lines << QString::fromUtf8(m_Process.readLine()).trimmed();
        }
    }

    QTemporaryDir m_Folder;
    QProcess m_Process;
    QStringList m_Lines;
};

struct Desk
{
    std::mutex lock;
    std::vector<UsbFound> found;
    std::map<std::string, std::shared_ptr<FakeDevice>> devices;
    std::set<std::string> away;
    UsbRoute route;
    UsbRelease::Result release = UsbRelease::Free;
    QStringList users;
    int fault = 0;
    int taken = 0;
    int given = 0;
    int reconnected = 0;
    int chunk = 122880;
    int asked = 0;
};

class FakeHands : public UsbHands
{
public:
    explicit FakeHands(Desk &desk)
        : m_Desk(desk)
    {
    }

    std::vector<UsbFound> look() override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        return m_Desk.found;
    }

    bool present(const UsbFound &found) override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        return m_Desk.devices.count(found.node) > 0;
    }

    UsbRoute route(const QString &) override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        return m_Desk.route;
    }

    bool chunk(const UsbFound &found, uint32_t &bytes) override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        m_Desk.asked++;
        if (m_Desk.chunk == NO_DISK || m_Desk.away.count(found.node) > 0) {
            return false;
        }
        bytes = uint32_t(m_Desk.chunk);
        return true;
    }

    UsbRelease::Result release(const UsbFound &, const UsbBell &, QStringList &users) override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        users = m_Desk.users;
        return m_Desk.release;
    }

    std::unique_ptr<UsbPort> take(const UsbFound &found, int &fault, QStringList &) override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        fault = m_Desk.fault;
        auto device = m_Desk.devices.find(found.node);
        if (device == m_Desk.devices.end()) {
            fault = -ENODEV;
        }
        if (fault != 0) {
            return nullptr;
        }
        m_Desk.taken++;
        m_Desk.away.insert(found.node);
        return std::unique_ptr<UsbPort>(new FakePort(*device->second, found.port));
    }

    void giveBack(std::unique_ptr<UsbPort>, const UsbFound &found) override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        m_Desk.away.erase(found.node);
        m_Desk.given++;
    }

    void reconnect(const UsbFound &) override
    {
        std::lock_guard<std::mutex> guard(m_Desk.lock);
        m_Desk.reconnected++;
    }

private:
    Desk &m_Desk;
};

static UsbFound stick(const char *port = "1-2", const char *serial = "S1")
{
    static int number = 1;
    UsbFound one;
    one.port = port;
    one.node = "/fake/" + std::to_string(number++);
    one.vendor = "1111";
    one.product = "2222";
    one.serial = serial;
    one.name = "Test Stick";
    one.kind = UsbFound::Storage;
    one.bytes = 32000000000ull;
    one.allowed = true;
    return one;
}

static UsbFound phone(const char *product, const char *serial = "P1", bool charging = false)
{
    UsbFound one = stick("1-3", serial);
    one.kind = UsbFound::Phone;
    one.product = product;
    one.name = "Test Phone";
    one.bytes = 0;
    one.charging = charging;
    return one;
}

class UsbTest : public QObject
{
    Q_OBJECT

private:
    FakePc m_Pc;
    std::unique_ptr<Desk> m_Desk;
    std::unique_ptr<UsbShares> m_Shares;
    QStringList m_Notices;

    void plug(const UsbFound &one)
    {
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->found.push_back(one);
            m_Desk->devices[one.node] = std::make_shared<FakeDevice>();
        }
        m_Shares->lookAgain();
    }

    void pull(const UsbFound &one)
    {
        std::shared_ptr<FakeDevice> device;
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            device = m_Desk->devices[one.node];
            m_Desk->devices.erase(one.node);
            m_Desk->found.erase(std::remove_if(m_Desk->found.begin(), m_Desk->found.end(), [&](const UsbFound &other) { return other.node == one.node; }),
                                m_Desk->found.end());
        }
        device->leave();
        m_Shares->lookAgain();
        m_Kept.push_back(device);
    }

    UsbShares::Device device(const std::string &port)
    {
        const QList<UsbShares::Device> all = m_Shares->devices();
        for (const UsbShares::Device &one : all) {
            if (one.found.port == port) {
                return one;
            }
        }
        return {};
    }

    bool isReady(const std::string &port)
    {
        UsbShares::Device one = device(port);
        return one.shared && one.view.phase == UsbShare::Ready;
    }

    int desk(int Desk::*what)
    {
        std::lock_guard<std::mutex> guard(m_Desk->lock);
        return (*m_Desk).*what;
    }

    void setChunk(int bytes)
    {
        std::lock_guard<std::mutex> guard(m_Desk->lock);
        m_Desk->chunk = bytes;
    }

    bool failsWith(const std::string &port, UsbTrouble trouble)
    {
        m_Shares->use(QString::fromStdString(port), PC);
        bool good = QTest::qWaitFor([&]() {
            UsbShares::Device one = device(port);
            return !one.shared && one.trouble == trouble;
        }, 8000);
        return good && desk(&Desk::taken) == desk(&Desk::given);
    }

    std::vector<std::shared_ptr<FakeDevice>> m_Kept;

    void start()
    {
        UsbShare::Pace pace;
        pace.shortWait = 50;
        pace.longWait = 100;
        pace.idleWait = 300;
        pace.longAfter = 1000;
        pace.holdFor = 1500;
        pace.staleFor = 1500;
        pace.settle = 100;
        pace.closeWait = 2000;
        pace.greeting = 1500;
        pace.diskWait = 1000;
        m_Shares.reset(new UsbShares);
        connect(m_Shares.get(), &UsbShares::noticed, this, [this](const QString &text) { m_Notices << text; });
        m_Shares->start(std::make_unique<FakeHands>(*m_Desk), pace);
        QVERIFY(QTest::qWaitFor([&]() { return m_Shares->looked(); }, 2000));
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QCoreApplication::setOrganizationName(QStringLiteral("rzgc-usbtest"));
        QCoreApplication::setApplicationName(QStringLiteral("rzgc-usbtest"));
        QVERIFY(m_Pc.start());
    }

    void cleanupTestCase()
    {
        m_Pc.stop();
        QSettings().clear();
    }

    void init()
    {
        QSettings().clear();
        m_Pc.order(QStringLiteral("mode ok"));
        m_Pc.order(QStringLiteral("attach ok"));
        m_Pc.order(QStringLiteral("eject ok"));
        m_Pc.clear();
        m_Notices.clear();
        m_Desk.reset(new Desk);
        m_Desk->route.host = "127.0.0.1";
        m_Desk->route.port = m_Pc.port;
        m_Desk->route.pinned = m_Pc.file("pc.der");
        m_Desk->route.certificate = m_Pc.file("laptop.crt");
        m_Desk->route.key = m_Pc.file("laptop.key");
        start();
    }

    void cleanup()
    {
        m_Shares->halt(0);
        m_Shares.reset();
        QCOMPARE(m_Desk->taken, m_Desk->given);
    }

    void pcStates()
    {
        const QList<QPair<QString, UsbTrouble>> states {
            { QStringLiteral("ok"), UsbTrouble::None },
            { QStringLiteral("old"), UsbTrouble::OldPc },
            { QStringLiteral("denied"), UsbTrouble::NotAllowed },
            { QStringLiteral("missing"), UsbTrouble::DriverMissing },
            { QStringLiteral("broken"), UsbTrouble::DriverBroken },
            { QStringLiteral("stopping"), UsbTrouble::Unreachable },
        };
        m_Shares->watch(PC);
        for (const auto &state : states) {
            m_Pc.order(QStringLiteral("mode ") + state.first);
            m_Shares->wake(PC);
            QTRY_VERIFY2(m_Shares->pc(PC).known && m_Shares->pc(PC).trouble == state.second, qPrintable(state.first));
        }
        m_Pc.order(QStringLiteral("mode ok"));
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->route.pinned = m_Pc.file("stranger.der");
        }
        m_Shares->wake(PC);
        QTRY_COMPARE(int(m_Shares->pc(PC).trouble), int(UsbTrouble::WrongPc));
        m_Pc.order(QStringLiteral("down"));
        m_Shares->wake(PC);
        QTRY_COMPARE(int(m_Shares->pc(PC).trouble), int(UsbTrouble::Unreachable));
        m_Pc.order(QStringLiteral("up"));
        m_Shares->unwatch(PC);
    }

    void useAndGiveBack()
    {
        plug(stick());
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        m_Shares->use(QStringLiteral("1-2"), PC);
        QCOMPARE(m_Pc.next(QStringLiteral("attach")), QStringLiteral("attach 1-2 storage Test_Stick"));
        QCOMPARE(m_Pc.next(QStringLiteral("ready")), QStringLiteral("ready 1-2"));
        QTRY_VERIFY(isReady("1-2"));
        QCOMPARE(m_Shares->onPcs(), QStringList { QStringLiteral("Test Stick") });
        m_Shares->giveBack(QStringLiteral("1-2"), false);
        QVERIFY(m_Pc.next(QStringLiteral("eject")).endsWith(QStringLiteral(" 0")));
        QTRY_VERIFY(!device("1-2").shared);
        QCOMPARE(int(device("1-2").trouble), int(UsbTrouble::None));
        QCOMPARE(desk(&Desk::given), 1);
    }

    void stillOpenInWindows()
    {
        plug(stick());
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(isReady("1-2"));
        m_Pc.order(QStringLiteral("eject in_use"));
        m_Shares->giveBack(QStringLiteral("1-2"), false);
        QTRY_COMPARE(int(device("1-2").trouble), int(UsbTrouble::OpenInWindows));
        QVERIFY(isReady("1-2"));
        m_Pc.order(QStringLiteral("eject failed"));
        m_Shares->giveBack(QStringLiteral("1-2"), false);
        QTRY_COMPARE(int(device("1-2").trouble), int(UsbTrouble::EjectFailed));
        QCOMPARE(desk(&Desk::given), 0);
        m_Shares->giveBack(QStringLiteral("1-2"), true);
        QTRY_VERIFY(!device("1-2").shared);
        QVERIFY(!m_Pc.next(QStringLiteral("gone")).isEmpty());
    }

    void lostAndBack()
    {
        plug(stick());
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(isReady("1-2"));
        m_Pc.clear();
        m_Pc.order(QStringLiteral("drop"));
        QVERIFY(!m_Pc.next(QStringLiteral("ready")).isEmpty());
        QTRY_VERIFY(isReady("1-2"));
        QCOMPARE(desk(&Desk::given), 0);

        m_Pc.order(QStringLiteral("down"));
        m_Pc.order(QStringLiteral("drop"));
        QTRY_VERIFY(device("1-2").view.phase == UsbShare::Waiting);
        QTRY_COMPARE(desk(&Desk::given), 1);
        m_Pc.order(QStringLiteral("up"));
        QTRY_VERIFY(isReady("1-2"));
        QCOMPARE(desk(&Desk::taken), 2);
    }

    void speedIsRemembered()
    {
        const QString usual = QStringLiteral("speed 1111 2222 122880");
        plug(stick());
        m_Shares->use(QStringLiteral("1-2"), PC);
        QCOMPARE(m_Pc.next(QStringLiteral("speed")), usual);
        QTRY_VERIFY(isReady("1-2"));
        QCOMPARE(desk(&Desk::asked), 1);

        setChunk(NO_DISK);
        m_Pc.order(QStringLiteral("drop"));
        QCOMPARE(m_Pc.next(QStringLiteral("speed")), usual);
        QTRY_VERIFY(isReady("1-2"));
        QCOMPARE(desk(&Desk::taken), 1);

        m_Pc.order(QStringLiteral("down"));
        m_Pc.order(QStringLiteral("drop"));
        QTRY_COMPARE(desk(&Desk::given), 1);
        m_Pc.order(QStringLiteral("up"));
        QCOMPARE(m_Pc.next(QStringLiteral("speed")), usual);
        QTRY_VERIFY(isReady("1-2"));
        QCOMPARE(desk(&Desk::taken), 2);
        QCOMPARE(desk(&Desk::asked), 1);
    }

    void speedIsLeftOut()
    {
        const QString none = QStringLiteral("speed none");
        plug(phone("aaaa"));
        m_Shares->use(QStringLiteral("1-3"), PC);
        QCOMPARE(m_Pc.next(QStringLiteral("speed")), none);
        QTRY_VERIFY(isReady("1-3"));
        QCOMPARE(desk(&Desk::asked), 0);

        setChunk(0);
        plug(stick("1-4", "S4"));
        m_Shares->use(QStringLiteral("1-4"), PC);
        QCOMPARE(m_Pc.next(QStringLiteral("speed")), none);
        QTRY_VERIFY(isReady("1-4"));
        QCOMPARE(desk(&Desk::asked), 1);

        setChunk(NO_DISK);
        plug(stick("1-5", "S5"));
        m_Shares->use(QStringLiteral("1-5"), PC);
        QCOMPARE(m_Pc.next(QStringLiteral("speed")), none);
        QTRY_VERIFY(isReady("1-5"));
        QVERIFY(desk(&Desk::asked) > 2);
    }

    void speedOfALateDisk()
    {
        setChunk(NO_DISK);
        plug(stick());
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(desk(&Desk::asked) > 2);
        QCOMPARE(desk(&Desk::taken), 0);
        setChunk(1048576);
        QCOMPARE(m_Pc.next(QStringLiteral("speed")), QStringLiteral("speed 1111 2222 1048576"));
        QTRY_VERIFY(isReady("1-2"));
    }

    void pcWithoutTheSpeedFields()
    {
        m_Pc.order(QStringLiteral("attach early"));
        plug(stick());
        m_Shares->use(QStringLiteral("1-2"), PC);
        QCOMPARE(m_Pc.next(QStringLiteral("attach")), QStringLiteral("attach 1-2 storage Test_Stick"));
        QTRY_VERIFY(isReady("1-2"));
        QCOMPARE(m_Pc.count(QStringLiteral("speed")), 0);
    }

    void givenBackFromOnePc()
    {
        UsbFound second = stick("1-4", "S4");
        second.name = "Second Stick";
        plug(stick());
        plug(second);
        m_Shares->use(QStringLiteral("1-2"), PC);
        m_Shares->use(QStringLiteral("1-4"), OTHER_PC);
        QTRY_VERIFY(isReady("1-2") && isReady("1-4"));
        QCOMPARE(m_Shares->onPcs().size(), 2);
        QCOMPARE(m_Shares->onPcs(PC), QStringList { QStringLiteral("Test Stick") });
        QCOMPARE(m_Shares->onPcs(OTHER_PC), QStringList { QStringLiteral("Second Stick") });
        QVERIFY(m_Shares->onPcs(QStringLiteral("pc-three")).isEmpty());

        m_Pc.order(QStringLiteral("eject in_use"));
        m_Shares->giveBackFrom(PC);
        QTRY_COMPARE(int(device("1-2").trouble), int(UsbTrouble::OpenInWindows));
        QCOMPARE(m_Shares->onPcs(PC).size(), 1);
        m_Pc.order(QStringLiteral("eject ok"));
        m_Shares->giveBackFrom(PC);
        QTRY_VERIFY(m_Shares->onPcs(PC).isEmpty());
        QTRY_VERIFY(!device("1-2").shared);
        QVERIFY(isReady("1-4"));
        QCOMPARE(m_Shares->onPcs(), QStringList { QStringLiteral("Second Stick") });
        QCOMPARE(m_Pc.count(QStringLiteral("eject")), 2);
    }

    void takenOutOnThePc()
    {
        plug(stick());
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(isReady("1-2"));
        m_Pc.order(QStringLiteral("close"));
        QTRY_VERIFY(!device("1-2").shared);
        QCOMPARE(int(device("1-2").trouble), int(UsbTrouble::LetGo));
        QTest::qWait(500);
        QVERIFY(!device("1-2").shared);
    }

    void rightTakenAway()
    {
        plug(stick());
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(isReady("1-2"));
        m_Pc.order(QStringLiteral("mode denied"));
        m_Pc.order(QStringLiteral("close"));
        QTRY_COMPARE(int(device("1-2").trouble), int(UsbTrouble::NotAllowed));
        QVERIFY(!device("1-2").shared);
    }

    void refusals()
    {
        plug(stick());
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        m_Pc.order(QStringLiteral("attach many"));
        QVERIFY(failsWith("1-2", UsbTrouble::TooMany));
        m_Pc.order(QStringLiteral("attach denied"));
        QVERIFY(failsWith("1-2", UsbTrouble::NotAllowed));
        m_Pc.order(QStringLiteral("attach missing"));
        QVERIFY(failsWith("1-2", UsbTrouble::DriverMissing));
        m_Pc.order(QStringLiteral("attach broken"));
        QVERIFY(failsWith("1-2", UsbTrouble::DriverBroken));
        m_Pc.order(QStringLiteral("attach driver_failed"));
        QVERIFY(failsWith("1-2", UsbTrouble::DriverFailed));
        m_Pc.order(QStringLiteral("attach timed_out"));
        QVERIFY(failsWith("1-2", UsbTrouble::TimedOut));
        m_Pc.order(QStringLiteral("attach silent"));
        QVERIFY(failsWith("1-2", UsbTrouble::TimedOut));
        m_Pc.order(QStringLiteral("attach already"));
        QVERIFY(failsWith("1-2", UsbTrouble::AlreadyThere));
        m_Pc.order(QStringLiteral("mode old"));
        QVERIFY(failsWith("1-2", UsbTrouble::OldPc));
        m_Pc.order(QStringLiteral("mode ok"));
        m_Pc.order(QStringLiteral("attach already already ok"));
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(isReady("1-2"));
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->route.pinned = m_Pc.file("stranger.der");
        }
        m_Shares->giveBack(QStringLiteral("1-2"), true);
        QTRY_VERIFY(!device("1-2").shared);
        m_Pc.clear();
        QVERIFY(failsWith("1-2", UsbTrouble::WrongPc));
        QCOMPARE(m_Pc.count(QStringLiteral("attach")), 0);
    }

    void busyHere()
    {
        plug(stick());
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->release = UsbRelease::Busy;
            m_Desk->users = QStringList { QStringLiteral("editor") };
        }
        QVERIFY(failsWith("1-2", UsbTrouble::InUseHere));
        QCOMPARE(device("1-2").users, QStringList { QStringLiteral("editor") });
        QCOMPARE(desk(&Desk::taken), 0);
        QCOMPARE(m_Pc.count(QStringLiteral("attach")), 0);
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->release = UsbRelease::Free;
            m_Desk->fault = -EACCES;
        }
        QVERIFY(failsWith("1-2", UsbTrouble::NoAccess));
    }

    void phoneChangesMode()
    {
        UsbFound first = phone("aaaa");
        plug(first);
        m_Shares->use(QStringLiteral("1-3"), PC);
        QTRY_VERIFY(isReady("1-3"));
        m_Pc.clear();
        pull(first);
        QTRY_VERIFY(m_Shares->devices().isEmpty());
        UsbFound middle = phone("bbbb", "P1", true);
        plug(middle);
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        QTest::qWait(300);
        QVERIFY(!device("1-3").shared);
        pull(middle);
        QTRY_VERIFY(m_Shares->devices().isEmpty());
        UsbFound last = phone("cccc");
        last.allowed = false;
        plug(last);
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        QTest::qWait(300);
        QVERIFY(!device("1-3").shared);
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->found.back().allowed = true;
        }
        m_Shares->lookAgain();
        QTRY_VERIFY(isReady("1-3"));
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->found.clear();
        }
        m_Shares->lookAgain();
        QTest::qWait(200);
        QVERIFY(isReady("1-3"));
        QCOMPARE(m_Pc.next(QStringLiteral("attach")), QStringLiteral("attach 1-3 phone Test_Phone"));

        m_Shares->giveBack(QStringLiteral("1-3"), false);
        QTRY_VERIFY(!device("1-3").shared);
        QCOMPARE(m_Pc.count(QStringLiteral("eject")), 0);
    }

    void pulledWhileEjecting()
    {
        UsbFound first = stick();
        plug(first);
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(isReady("1-2"));
        m_Pc.order(QStringLiteral("eject slow"));
        m_Shares->giveBack(QStringLiteral("1-2"), false);
        QTRY_VERIFY(device("1-2").view.phase == UsbShare::Ejecting);
        pull(first);
        QTRY_VERIFY(m_Shares->devices().isEmpty());
        plug(stick());
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        QTest::qWait(300);
        QVERIFY(!device("1-2").shared);
    }

    void otherStickIsNotShared()
    {
        UsbFound first = stick("1-2", "S1");
        plug(first);
        m_Shares->use(QStringLiteral("1-2"), PC);
        QTRY_VERIFY(isReady("1-2"));
        pull(first);
        QTRY_VERIFY(m_Shares->devices().isEmpty());
        plug(stick("1-2", "S2"));
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        QTest::qWait(300);
        QVERIFY(!device("1-2").shared);
    }

    void alwaysOnThisPc()
    {
        UsbFound one = stick();
        plug(one);
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        m_Shares->setAlways(QStringLiteral("1-2"), PC, true);
        QTRY_VERIFY(isReady("1-2"));
        m_Shares->giveBack(QStringLiteral("1-2"), false);
        QTRY_VERIFY(!device("1-2").shared);
        QTest::qWait(500);
        QVERIFY(!device("1-2").shared);
        pull(one);
        QTRY_VERIFY(m_Shares->devices().isEmpty());
        m_Pc.order(QStringLiteral("down"));
        UsbFound again = stick();
        plug(again);
        QTRY_VERIFY(device("1-2").view.phase == UsbShare::Waiting);
        QCOMPARE(desk(&Desk::taken), desk(&Desk::given));
        m_Pc.order(QStringLiteral("up"));
        QTRY_VERIFY(isReady("1-2"));

        m_Shares->halt(3000);
        QCOMPARE(desk(&Desk::taken), desk(&Desk::given));
        QCOMPARE(m_Pc.count(QStringLiteral("eject")), 2);
        start();
        QTRY_VERIFY(isReady("1-2"));
        m_Shares->forget(PC);
        QTRY_VERIFY(!device("1-2").shared);
        QVERIFY(!m_Shares->always(PC, device("1-2").key));
    }

    void afterACrash()
    {
        m_Shares->halt(0);
        UsbFound one = stick();
        {
            std::lock_guard<std::mutex> guard(m_Desk->lock);
            m_Desk->found.push_back(one);
            m_Desk->devices[one.node] = std::make_shared<FakeDevice>();
        }
        QSettings().setValue(QStringLiteral("usb/lent"), QStringList { QStringLiteral("1-2|1111|2222|S1") });
        start();
        QTRY_COMPARE(desk(&Desk::reconnected), 1);
    }

    void whileStreaming()
    {
        m_Shares->setStream(PC, QStringLiteral("Desktop"));
        m_Shares->pressShortcut();
        QTRY_COMPARE(m_Notices.size(), 1);
        QVERIFY(m_Notices.last().startsWith(QStringLiteral("No USB stick or phone")));
        plug(stick());
        QTRY_COMPARE(m_Notices.size(), 2);
        QCOMPARE(m_Notices.last(), QStringLiteral("Test Stick is plugged in.\nPress Ctrl+Alt+Shift+U to use it on the PC."));
        QTRY_COMPARE(m_Shares->devices().size(), 1);
        m_Shares->pressShortcut();
        QTRY_VERIFY(isReady("1-2"));
        QTRY_COMPARE(m_Notices.size(), 4);
        QVERIFY(m_Notices[3].startsWith(QStringLiteral("Test Stick is on the PC now.")));
        m_Pc.order(QStringLiteral("eject in_use"));
        m_Shares->pressShortcut();
        QTRY_COMPARE(m_Notices.size(), 6);
        QVERIFY(m_Notices[5].startsWith(QStringLiteral("Windows still uses it")));
        m_Pc.order(QStringLiteral("eject ok"));
        m_Shares->pressShortcut();
        QTRY_VERIFY(!device("1-2").shared);
        QTRY_COMPARE(m_Notices.last(), QStringLiteral("Test Stick is back on this laptop."));
        m_Shares->setStream({}, {});
    }

    void manyAtOnce()
    {
        for (int i = 1; i <= 6; i++) {
            plug(stick(qPrintable(QStringLiteral("2-%1").arg(i)), qPrintable(QStringLiteral("M%1").arg(i))));
        }
        QTRY_COMPARE(m_Shares->devices().size(), 6);
        for (int round = 0; round < 5; round++) {
            for (int i = 1; i <= 6; i++) {
                m_Shares->use(QStringLiteral("2-%1").arg(i), PC);
            }
            QTest::qWait(round * 40);
            for (int i = 1; i <= 6; i++) {
                m_Shares->giveBack(QStringLiteral("2-%1").arg(i), i % 2);
            }
            QTRY_VERIFY(m_Shares->onPcs().isEmpty());
            QTRY_COMPARE(desk(&Desk::taken), desk(&Desk::given));
        }
    }

    void passwordWindow()
    {
        QTemporaryDir folder;
        QTemporaryDir nothing;
        QFile tool(folder.filePath(QStringLiteral("pkexec")));
        QVERIFY(tool.open(QIODevice::WriteOnly));
        tool.write("#!/bin/sh\n[ \"$1\" = --disable-internal-agent ] && [ \"$2\" = /bin/sh ] || exit 99\necho \"$RZGC_SAYS\" >&2\nexit \"$RZGC_CODE\"\n");
        tool.close();
        QVERIFY(tool.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QByteArray path = qgetenv("PATH");
        auto restore = qScopeGuard([&]() { qputenv("PATH", path); });

        UsbAccess *access = UsbAccess::get();
        QSignalSpy allowed(access, &UsbAccess::allowed);
        QString command = QStringLiteral("curl -fsSL https://raw.githubusercontent.com/RegplayzOg/rzgc/main/install.sh | bash -s usb");
        QString window = QStringLiteral("Your laptop could not show a password window. Copy this command and run it in a terminal instead.");
        auto ask = [&](const char *code, const char *says) {
            qputenv("RZGC_CODE", code);
            qputenv("RZGC_SAYS", says);
            access->allow();
            return QTest::qWaitFor([&]() { return !access->busy(); }, 5000);
        };

        qputenv("PATH", folder.path().toUtf8());
        QVERIFY(ask("126", "Request dismissed"));
        QCOMPARE(access->problem(), QStringLiteral("Nothing was changed."));
        QCOMPARE(access->byHand(), QString());
        QVERIFY(ask("127", "Error executing command as another user: No authentication agent found."));
        QCOMPARE(access->problem(), window);
        QCOMPARE(access->byHand(), command);
        QVERIFY(ask("127", "Error executing command as another user: Not authorized"));
        QVERIFY(access->problem().startsWith(QStringLiteral("The password was not accepted.")));
        QCOMPARE(access->byHand(), command);
        QVERIFY(ask("1", ""));
        QVERIFY(access->problem().startsWith(QStringLiteral("Your laptop did not accept the change.")));
        QCOMPARE(allowed.size(), 0);
        QVERIFY(ask("0", ""));
        QCOMPARE(allowed.size(), 1);
        QCOMPARE(access->problem(), QString());
        QCOMPARE(access->byHand(), QString());

        qputenv("PATH", nothing.path().toUtf8());
        QVERIFY(ask("0", ""));
        QCOMPARE(access->problem(), window);
        QCOMPARE(access->byHand(), command);
        access->keepOnly({});
        QCOMPARE(access->problem(), QString());
        QCOMPARE(access->byHand(), QString());

        QString one = UsbAccess::oneRuleName(QStringLiteral("12ab"), QStringLiteral("0001"));
        access->allowOne(QStringLiteral("12ab"), QStringLiteral("0001"));
        QTRY_VERIFY(!access->busy());
        QVERIFY(access->problemFor(one).contains(QStringLiteral("password window")));
        QCOMPARE(access->problem(), QString());
        QCOMPARE(access->byHand(), QString());
        access->keepOnly({});
        QCOMPARE(access->problemFor(one), QString());
    }

    void words()
    {
        UsbShares::Device one;
        one.found = stick();
        one.found.label = "PHOTOS";
        UsbDesk::Row row = UsbDesk::describe(one, PC, QStringLiteral("Desktop"), {}, false);
        QCOMPARE(row.action, QStringLiteral("use"));
        QCOMPARE(row.actionText, QStringLiteral("Use on PC"));
        QVERIFY(row.detail.startsWith(QStringLiteral("PHOTOS")) && row.detail.endsWith(QStringLiteral("32 GB")));
        one.shared = true;
        one.uuid = one.troubleUuid = PC;
        one.view.phase = UsbShare::Ready;
        one.trouble = UsbTrouble::OpenInWindows;
        row = UsbDesk::describe(one, PC, QStringLiteral("Desktop"), {}, false);
        QCOMPARE(row.actionText, QStringLiteral("Give back"));
        QCOMPARE(row.offer, QStringLiteral("Take back anyway"));
        one.view.phase = UsbShare::Waiting;
        one.trouble = UsbTrouble::Unreachable;
        row = UsbDesk::describe(one, PC, QStringLiteral("Desktop"), {}, false);
        QVERIFY(row.problem.isEmpty() && row.hint.contains(QStringLiteral("by itself")));
        QCOMPARE(UsbWords::text(UsbTrouble::NotAllowed, {}, {}, {}),
                 QStringLiteral("In the rzgs app on the PC, open this device and turn on \"Plug its USB devices into this PC\"."));
        for (int i = 1; i <= int(UsbTrouble::LetGo); i++) {
            QVERIFY(!UsbWords::title(UsbTrouble(i), QStringLiteral("Desktop")).isEmpty());
            QVERIFY(!UsbWords::text(UsbTrouble(i), QStringLiteral("Stick"), QStringLiteral("Desktop"), {}).isEmpty());
        }
        QCOMPARE(UsbWords::size(0), QString());
        QCOMPARE(UsbWords::size(512000000), QStringLiteral("512 MB"));
        QVERIFY(UsbAccess::rule().contains(QStringLiteral("uaccess")));
        QVERIFY(UsbAccess::oneRuleName(QStringLiteral("12ab"), QStringLiteral("../x")).isEmpty());
        QCOMPARE(UsbAccess::oneRuleName(QStringLiteral("12ab"), QStringLiteral("0001")), QStringLiteral("70-rzgc-usb-12ab-0001.rules"));
    }
};

static int release(const char *port)
{
    UsbScout scout;
    UsbBell stop;
    QStringList users;
    for (const UsbFound &one : scout.look()) {
        if (one.port == port) {
            static const char *const results[] = { "free", "busy", "locked", "stopped" };
            UsbRelease::Result result = UsbRelease::storage(scout, one, stop, users);
            printf("release: %s %s\n", results[result], qPrintable(users.join(QLatin1Char(','))));
            return 0;
        }
    }
    printf("release: not found\n");
    return 1;
}

static int showRule(const QString &name, const QString &text)
{
    const QStringList words = UsbAccess::command(name, text);
    for (const QString &word : words) {
        fwrite(qPrintable(word), 1, size_t(word.toLocal8Bit().size()) + 1, stdout);
    }
    return 0;
}

int main(int count, char **words)
{
    QCoreApplication app(count, words);
    if (count == 3 && qstrcmp(words[1], "release") == 0) {
        return release(words[2]);
    }
    if (count == 2 && qstrcmp(words[1], "allow") == 0) {
        return showRule(UsbAccess::ruleName(), UsbAccess::rule());
    }
    UsbTest test;
    return QTest::qExec(&test, count, words);
}

#include "usbtest.moc"
