#include "fileengine.h"
#include "fileitem.h"
#include "filepaths.h"
#include "filestream.h"
#include "filewords.h"
#include "subtitles.h"

#include <QCryptographicHash>
#include <QDir>
#include <QJsonArray>
#include <QProcess>
#include <QRandomGenerator>
#include <QSslKey>
#include <QTemporaryDir>
#include <QtTest>

class FilesTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_Dir;
    QProcess m_Server;
    PcLink m_Link;
    QString m_Root;
    QString m_Local;

    static QByteArray noise(qint64 size, quint32 seed)
    {
        QByteArray data(size, Qt::Uninitialized);
        QRandomGenerator random(seed);
        random.generate(reinterpret_cast<quint32 *>(data.data()), reinterpret_cast<quint32 *>(data.data()) + size / 4);
        for (qint64 i = size / 4 * 4; i < size; i++) {
            data[i] = char(i);
        }
        return data;
    }

    static void put(const QString &path, const QByteArray &data)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(data), data.size());
    }

    static QByteArray hash(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return "missing";
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(&file);
        return hash.result().toHex();
    }

    QJsonObject control(const WireQuery &query)
    {
        FileWire wire;
        QByteArray route = "../control";
        return fileCall(wire, m_Link, newFileToken(), "GET", route.constData(), query).json();
    }

    static BatchView wait(FileEngine &engine, int id, int limit = 60000)
    {
        QElapsedTimer clock;
        clock.start();
        BatchView view;
        while (clock.elapsed() < limit) {
            for (const BatchView &one : engine.look()) {
                if (one.id == id) {
                    view = one;
                }
            }
            if (view.over()) {
                break;
            }
            QThread::msleep(10);
        }
        return view;
    }

    RemotePick pick(const QString &name)
    {
        QFileInfo info(m_Root + '/' + name);
        RemotePick pick;
        pick.path = "D:\\" + QString(name).replace('/', '\\');
        pick.name = info.fileName();
        pick.isFolder = info.isDir();
        pick.size = pick.isFolder ? 0 : info.size();
        pick.modified = info.lastModified().toMSecsSinceEpoch();
        return pick;
    }

    QString target(const QString &name)
    {
        QString path = m_Local + '/' + name;
        QDir().mkpath(path);
        return path;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_Dir.isValid());
        m_Root = m_Dir.filePath("root");
        m_Local = m_Dir.filePath("local");
        QDir().mkpath(m_Root);
        QString python = qEnvironmentVariable("PYTHON", "python3");
        m_Server.setProcessChannelMode(QProcess::ForwardedErrorChannel);
        m_Server.start(python, { QFINDTESTDATA("server.py"), m_Root, m_Dir.filePath("certificates") });
        QVERIFY(m_Server.waitForStarted());
        QVERIFY(m_Server.waitForReadyRead(30000));
        m_Link.port = m_Server.readLine().trimmed().toUShort();
        m_Link.uuid = "test";
        m_Link.name = "Gaming PC";
        m_Link.host = "127.0.0.1";
        m_Link.online = true;
        m_Link.certificate = QSslCertificate::fromPath(m_Dir.filePath("certificates/server.crt")).value(0);
        QFile key(m_Dir.filePath("certificates/client.key"));
        QVERIFY(key.open(QIODevice::ReadOnly));
        QSslConfiguration identity = QSslConfiguration::defaultConfiguration();
        identity.setLocalCertificate(QSslCertificate::fromPath(m_Dir.filePath("certificates/client.crt")).value(0));
        identity.setPrivateKey(QSslKey(key.readAll(), QSsl::Rsa));
        FileLinks::get()->setIdentity(identity);
        FileLinks::get()->put(m_Link);
        put(m_Root + "/big.bin", noise(60 << 20, 1));
    }

    void cleanupTestCase()
    {
        m_Server.write("\n");
        m_Server.closeWriteChannel();
        if (!m_Server.waitForFinished(5000)) {
            m_Server.kill();
            m_Server.waitForFinished();
        }
    }

    void init()
    {
        control(WireQuery().add("cuts", 0).add("rate", 0).add("delay", 0).add("mode", QString("rwo")).add("reset", 1));
    }

    void cleanup()
    {
        QDir(m_Local).removeRecursively();
    }

    void paths()
    {
        using namespace FilePaths;
        QCOMPARE(join("C:\\", "a"), "C:\\a");
        QCOMPARE(join("C:\\a", "b"), "C:\\a\\b");
        QCOMPARE(FilePaths::parent("C:\\a\\b"), "C:\\a");
        QCOMPARE(FilePaths::parent("C:\\a"), "C:\\");
        QCOMPARE(FilePaths::parent("C:\\"), QString());
        QCOMPARE(FilePaths::parent("\\\\nas\\films"), QString());
        QCOMPARE(FilePaths::parent("\\\\nas\\films\\new"), "\\\\nas\\films");
        QCOMPARE(name("C:\\"), "C:");
        QCOMPARE(name("C:\\a\\b.txt"), "b.txt");
        QCOMPARE(crumbs("C:\\a\\b").size(), 3);
        QCOMPARE(crumbs("\\\\nas\\films\\new").first().name, "\\\\nas\\films");
        QCOMPARE(extension("Movie.MKV"), "mkv");
        QCOMPARE(extension(".gitignore"), QString());
        QCOMPARE(extension("name."), QString());
        QCOMPARE(stem("a.b.c"), "a.b");
        QVERIFY(same("C:\\Users\\", "c:\\users"));
        QVERIFY(inside("C:\\a\\b", "c:\\A"));
        QVERIFY(!inside("C:\\ab", "C:\\a"));
        QCOMPARE(nameProblem("ok.txt"), QString());
        QCOMPARE(nameProblem("  "), "empty");
        QCOMPARE(nameProblem("a:b"), "letters");
        QCOMPARE(nameProblem("a."), "ends");
        QCOMPARE(nameProblem("con.txt"), "reserved");
        QCOMPARE(localName("..\\..\\evil"), ".._.._evil");
        QCOMPARE(localName(".."), "_");
        QCOMPARE(localName("../a"), ".._a");
        QVERIFY(localName(QString(400, QChar(0x6587)) + ".txt").toUtf8().size() <= 230);
        QVERIFY(localName(QString(400, QChar(0x6587)) + ".txt").endsWith(".txt"));
    }

    void freeNames()
    {
        QString folder = target("names");
        QCOMPARE(FilePaths::freeName(folder, "a.txt"), "a.txt");
        put(folder + "/a.txt", "1");
        QCOMPARE(FilePaths::freeName(folder, "a.txt"), "a (2).txt");
        put(folder + "/a (2).txt", "1");
        QCOMPARE(FilePaths::freeName(folder, "a.txt"), "a (3).txt");
        QCOMPARE(FilePaths::freeName(folder, "b", { "B" }), "b (2)");
    }

    void sorting()
    {
        QStringList names = { "file10.txt", "File2.txt", "file1.txt", "file02b.txt", "a.png", "Z", "b10", "b9" };
        QList<FileItem> items;
        int number = 0;
        for (const QString &name : names) {
            QJsonObject one;
            one["n"] = name;
            one["m"] = 1000 + number;
            one["s"] = 100 - number;
            if (name == "Z") {
                one["d"] = 1;
            }
            items.append(FileItem::read(one, "D:\\"));
            number++;
        }
        FileOrder::sort(items, FileOrder::Name);
        QStringList sorted;
        for (const FileItem &item : items) {
            sorted.append(item.name);
        }
        QCOMPARE(sorted, QStringList({ "Z", "a.png", "b9", "b10", "file1.txt", "File2.txt", "file02b.txt", "file10.txt" }));
        FileOrder::sort(items, FileOrder::Newest);
        QCOMPARE(items[1].name, "b9");
        FileOrder::sort(items, FileOrder::Oldest);
        QCOMPARE(items[1].name, "file10.txt");
        FileOrder::sort(items, FileOrder::Largest);
        QCOMPARE(items[1].name, "file10.txt");
        FileOrder::sort(items, FileOrder::Type);
        QCOMPARE(items[1].name, "a.png");
    }

    void opening()
    {
        QCOMPARE(FileKind::way("Holiday.mp4", false), FileKind::PlayVideo);
        QCOMPARE(FileKind::way("Song.FLAC", false), FileKind::PlayMusic);
        QCOMPARE(FileKind::way("a.jpg", false), FileKind::ShowPicture);
        QCOMPARE(FileKind::way("notes.txt", false), FileKind::ShowText);
        QCOMPARE(FileKind::way("start.bat", false), FileKind::ShowText);
        QCOMPARE(FileKind::way("README", false), FileKind::ShowText);
        QCOMPARE(FileKind::way("a.pdf", false), FileKind::OpenOutside);
        QCOMPARE(FileKind::way("a.zip", false), FileKind::OpenOutside);
        QCOMPARE(FileKind::way("setup.exe", false), FileKind::NeverStart);
        QCOMPARE(FileKind::way("x", true), FileKind::OpenFolder);
        for (const char *name : { "a.exe", "a.msi", "a.bat", "a.CMD", "a.ps1", "a.sh", "a.desktop", "a.lnk", "a.jar", "a.vbs",
                                  "a.reg", "a.js", "a.hta", "a.scr", "a.pif", "a.url", "a.AppImage", "a.py", "a.pdf.exe" }) {
            QVERIFY2(FileKind::neverStart(name), name);
        }
        for (const char *name : { "a.pdf", "a.docx", "a.zip", "a.mp4", "a" }) {
            QVERIFY2(!FileKind::neverStart(name), name);
        }
    }

    void words()
    {
        QCOMPARE(FileWords::clock(65000), "1:05");
        QCOMPARE(FileWords::clock(3665000), "1:01:05");
        QCOMPARE(FileWords::clock(65000, true), "0:01:05");
        QCOMPARE(FileWords::timeLeft(125), "2 min left");
        QCOMPARE(FileWords::timeLeft(3), "almost done");
        QCOMPARE(FileWords::size(512), "512 bytes");
        QCOMPARE(FileWords::speed(38.0 * 1024 * 1024), "38 MB/s");
        for (const char *code : { "lost", "denied", "in_use", "local_full", "anything" }) {
            QVERIFY(!FileWords::problemText(code, "Gaming PC").contains('%'));
        }
    }

    void spans()
    {
        FileSpans spans;
        spans.add(10, 20);
        spans.add(30, 40);
        QCOMPARE(spans.total(), 20);
        FileSpan gap;
        QVERIFY(spans.gap(0, 50, &gap));
        QCOMPARE(gap.from, 0);
        QCOMPARE(gap.to, 10);
        QVERIFY(spans.gap(12, 50, &gap));
        QCOMPARE(gap.from, 20);
        QCOMPARE(gap.to, 30);
        spans.add(20, 30);
        QCOMPARE(spans.spans().size(), 1);
        QVERIFY(spans.covers(10, 40));
        spans.remove(15, 18);
        QCOMPARE(spans.total(), 27);
        QVERIFY(!spans.covers(10, 40));
        spans.add(0, 100);
        QVERIFY(!spans.gap(0, 100, &gap));
        QCOMPARE(FileSpans::fromJson(spans.toJson(), 100).total(), 100);
        QCOMPARE(FileSpans::fromJson(spans.toJson(), 99).total(), 0);
    }

    void tuner()
    {
        auto run = [](std::function<double(int)> speed) {
            LaneTuner tuner(2, 4);
            double bytes = 0;
            int most = 0;
            for (qint64 now = 0; now < 30000; now += 100) {
                tuner.sample(now, qint64(bytes));
                bytes += speed(tuner.lanes()) * 100;
                most = qMax(most, tuner.lanes());
            }
            return qMakePair(tuner.lanes(), most);
        };
        QCOMPARE(run([](int lanes) { return lanes * 1000.0; }), qMakePair(4, 4));
        QCOMPARE(run([](int) { return 5000.0; }), qMakePair(2, 3));
        QCOMPARE(run([](int lanes) { return qMin(3, lanes) * 1000.0; }), qMakePair(3, 4));
    }

    void subtitleFiles()
    {
        QStringList names = { "Holiday.mp4", "Holiday.srt", "Holiday.en.srt", "Holiday.de.forced.vtt", "Holiday 2.srt",
                              "Holidays.srt", "holiday_Spanish.SRT", "Other.srt", "Holiday.txt" };
        QStringList found;
        QStringList labels;
        for (const SubtitleFile &file : Subtitles::beside("Holiday.mp4", names)) {
            found.append(file.name);
            labels.append(file.label);
        }
        QCOMPARE(found, QStringList({ "Holiday.srt", "Holiday 2.srt", "Holiday.en.srt", "holiday_Spanish.SRT", "Holiday.de.forced.vtt" }));
        QCOMPARE(labels[2], "English");
        QCOMPARE(labels[3], "Spanish");
        QCOMPARE(labels[4], "German");

        found.clear();
        for (const SubtitleFile &file : Subtitles::beside("Holiday.mp4", { "Holiday.de.srt", "Holiday.en.srt", "Holiday.es.srt" }, { "Spanish", "English" })) {
            found.append(file.name);
        }
        QCOMPARE(found, QStringList({ "Holiday.es.srt", "Holiday.en.srt", "Holiday.de.srt" }));
    }

    void subtitleText()
    {
        QString srt = QString::fromUtf8("\xEF\xBB\xBF" "1\r\n00:00:01,000 --> 00:00:03,500\r\n<i>Hello</i>\r\nyou &amp; me\r\n\r\n"
                                        "2\r\n00:00:03,000 --> 00:00:04,000\r\n{\\an8}Top\r\n\r\n3\r\n01:00:00,000 --> 01:00:01,000\r\nLate\r\n");
        Subtitles subtitles;
        subtitles.set(Subtitles::parse(srt));
        QCOMPARE(subtitles.at(0), QString());
        QCOMPARE(subtitles.at(1000), "Hello\nyou & me");
        QCOMPARE(subtitles.at(3200), "Hello\nyou & me\nTop");
        QCOMPARE(subtitles.at(3600), "Top");
        QCOMPARE(subtitles.at(4000), QString());
        QCOMPARE(subtitles.at(3600500), "Late");
        QList<SubtitleLine> vtt = Subtitles::parse("WEBVTT\n\nNOTE x\n\nintro\n00:01.500 --> 00:02.000 align:start\nHi\n");
        QCOMPARE(vtt.size(), 1);
        QCOMPARE(vtt[0].from, 1500);
        QCOMPARE(vtt[0].text, "Hi");
        QCOMPARE(Subtitles::decode(QByteArray("caf\xC3\xA9")), QString::fromUtf8("caf\xC3\xA9"));
        QVERIFY(Subtitles::decode(QByteArray("caf\xE9 noir")).startsWith("caf"));
        QByteArray wide("\xFF\xFE" "a\0b\0", 6);
        QCOMPARE(Subtitles::decode(wide), "ab");
    }

    void answers()
    {
        FileWire wire;
        FileTokenPtr token = newFileToken();
        FileCallResult places = fileCall(wire, m_Link, token, "GET", "places", {});
        QCOMPARE(places.problem, QString());
        QCOMPARE(places.json().value("pc").toString(), "Gaming PC");
        QCOMPARE(fileCall(wire, m_Link, token, "GET", "list", WireQuery().add("path", QString("D:\\nope"))).problem, "not_found");
        QCOMPARE(fileCall(wire, m_Link, token, "GET", "strange", {}).problem, "no_files");
        QCOMPARE(fileCall(wire, m_Link, token, "GET", "../serverinfo", {}).problem, "no_files");
        control(WireQuery().add("mode", QString("none")));
        QCOMPARE(fileCall(wire, m_Link, token, "GET", "places", {}).problem, "no_permission");
        PcLink wrong = m_Link;
        wrong.certificate = FileLinks::get()->identity().localCertificate();
        QCOMPARE(fileCall(wire, wrong, token, "GET", "places", {}).problem, "wrong_pc");
        PcLink nobody = m_Link;
        nobody.port = 1;
        QCOMPARE(fileCall(wire, nobody, token, "GET", "places", {}).problem, "lost");
        token->cancel();
        QCOMPARE(fileCall(wire, m_Link, token, "GET", "places", {}).problem, "cancelled");
    }

    void oneConnectionForManyCalls()
    {
        FileWire wire;
        for (int i = 0; i < 10; i++) {
            QVERIFY(fileCall(wire, m_Link, newFileToken(), "GET", "places", {}).ok());
        }
        QCOMPARE(control({}).value("connections").toInt(), 2);
    }

    void bigDownload()
    {
        control(WireQuery().add("rate", 12 << 20));
        FileEngine engine;
        QString folder = target("big");
        put(folder + "/big.bin", "mine");
        BatchView view = wait(engine, engine.download("test", { pick("big.bin") }, folder, "big.bin"));
        QCOMPARE(view.state, BatchView::Finished);
        QCOMPARE(view.problem, QString());
        QCOMPARE(view.results, QStringList({ folder + "/big (2).bin" }));
        QCOMPARE(hash(folder + "/big (2).bin"), hash(m_Root + "/big.bin"));
        QFile mine(folder + "/big.bin");
        QVERIFY(mine.open(QIODevice::ReadOnly));
        QCOMPARE(mine.readAll(), "mine");
        QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 2);
        QVERIFY(qAbs(QFileInfo(folder + "/big (2).bin").lastModified().toMSecsSinceEpoch()
                     - QFileInfo(m_Root + "/big.bin").lastModified().toMSecsSinceEpoch()) < 2000);
        QJsonObject told = control({});
        QVERIFY(told.value("most").toInt() >= 3);
        QVERIFY(told.value("most").toInt() <= 5);
        QVERIFY(engine.record().value("parts").toObject().isEmpty());
    }

    void cutDownload()
    {
        control(WireQuery().add("cuts", 9));
        FileEngine engine;
        QString folder = target("cut");
        BatchView view = wait(engine, engine.download("test", { pick("big.bin") }, folder, "big.bin"));
        QCOMPARE(view.state, BatchView::Finished);
        QCOMPARE(view.problem, QString());
        QCOMPARE(hash(folder + "/big.bin"), hash(m_Root + "/big.bin"));
    }

    void continuesAfterRestart()
    {
        QString folder = target("again");
        QJsonObject saved;
        qint64 before = 0;
        {
            control(WireQuery().add("rate", 8 << 20));
            FileEngine engine;
            int id = engine.download("test", { pick("big.bin") }, folder, "big.bin");
            QTRY_VERIFY_WITH_TIMEOUT(engine.look().value(0).moved > (12 << 20), 20000);
            control(WireQuery().add("mode", QString("none")).add("cuts", 50));
            QTRY_VERIFY_WITH_TIMEOUT(engine.look().value(0).state == BatchView::Stuck, 20000);
            QCOMPARE(engine.look().value(0).id, id);
            QTest::qWait(300);
            saved = engine.record();
            before = engine.look().value(0).moved;
        }
        QCOMPARE(saved.value("batches").toArray().size(), 1);
        QCOMPARE(saved.value("parts").toObject().size(), 1);
        control(WireQuery().add("mode", QString("rwo")).add("cuts", 0).add("rate", 0).add("reset", 1));
        {
            FileEngine engine;
            engine.restore(saved);
            BatchView view = engine.look().value(0);
            QCOMPARE(view.state, BatchView::Stuck);
            QCOMPARE(view.problem, "paused");
            QVERIFY(view.moved >= (8 << 20));
            engine.retry(view.id);
            view = wait(engine, view.id);
            QCOMPARE(view.state, BatchView::Finished);
            QCOMPARE(hash(folder + "/big.bin"), hash(m_Root + "/big.bin"));
            QVERIFY(view.wire <= (60 << 20) - before + (4 << 20));
        }
        QCOMPARE(QDir(folder).entryList(QDir::Files), QStringList({ "big.bin" }));
    }

    void changedDownload()
    {
        QString folder = target("changed");
        put(m_Root + "/turn.bin", noise(40 << 20, 2));
        control(WireQuery().add("rate", 6 << 20));
        FileEngine engine;
        int id = engine.download("test", { pick("turn.bin") }, folder, "turn.bin");
        QTRY_VERIFY_WITH_TIMEOUT(engine.look().value(0).moved > (6 << 20), 20000);
        QFile::remove(m_Root + "/turn.bin");
        put(m_Root + "/turn.bin", noise(38 << 20, 3));
        control(WireQuery().add("rate", 0));
        BatchView view = wait(engine, id);
        QCOMPARE(view.state, BatchView::Finished);
        QCOMPARE(view.problem, QString());
        QCOMPARE(hash(folder + "/turn.bin"), hash(m_Root + "/turn.bin"));
        QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 1);
        QFile::remove(m_Root + "/turn.bin");
    }

    void folderDownload()
    {
        for (int i = 0; i < 120; i++) {
            put(m_Root + QString("/many/part %1/%2 & #1 100%.dat").arg(i % 6).arg(i), noise(1000 + i * 700, i));
        }
        put(m_Root + QString::fromUtf8("/many/\xE6\x96\x87\xE4\xBB\xB6/\xE0\xAE\xA4.txt"), "x");
        put(m_Root + "/many/empty.bin", {});
        QDir().mkpath(m_Root + "/many/nothing");
        control(WireQuery().add("cuts", 5).add("delay", 5));
        FileEngine engine;
        QString folder = target("folder");
        QDir().mkpath(folder + "/many");
        BatchView view = wait(engine, engine.download("test", { pick("many") }, folder, "many"));
        QCOMPARE(view.state, BatchView::Finished);
        QCOMPARE(view.problem, QString());
        QCOMPARE(view.files, 122);
        QCOMPARE(view.ready, 122);
        for (int i = 0; i < 120; i++) {
            QString name = QString("/part %1/%2 & #1 100%.dat").arg(i % 6).arg(i);
            QCOMPARE(hash(folder + "/many (2)" + name), hash(m_Root + "/many" + name));
        }
        QVERIFY(QFileInfo(folder + "/many (2)/nothing").isDir());
        QVERIFY(QFileInfo(folder + "/many (2)/empty.bin").exists());
        QVERIFY(QDir(folder + "/many").isEmpty());
        QJsonObject told = control({});
        QVERIFY(told.value("most").toInt() >= 4);
        QVERIFY(told.value("most").toInt() <= 7);
        QVERIFY(told.value("connections").toInt() < 40);
    }

    void cancelledDownload()
    {
        control(WireQuery().add("rate", 4 << 20));
        FileEngine engine;
        QString folder = target("cancel");
        int id = engine.download("test", { pick("big.bin"), pick("many/part 1/1 & #1 100%.dat") }, folder, "two");
        QTRY_VERIFY_WITH_TIMEOUT(engine.look().value(0).moved > (4 << 20), 20000);
        engine.cancel(id);
        QVERIFY(engine.look().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(QDir(folder).entryList({ "*.part" }, QDir::Files).isEmpty(), 5000);
    }

    void missingFiles()
    {
        RemotePick gone = pick("many/empty.bin");
        gone.path = "D:\\gone.bin";
        gone.name = "gone.bin";
        gone.size = 10;
        FileEngine engine;
        QString folder = target("missing");
        BatchView view = wait(engine, engine.download("test", { gone, pick("many/part 1/1 & #1 100%.dat") }, folder, "two"));
        QCOMPARE(view.state, BatchView::Finished);
        QCOMPARE(view.failed, 1);
        QCOMPARE(view.ready, 1);
        QCOMPARE(view.problem, "not_found");
    }

    void unwritableFolder()
    {
        QString folder = target("blocked");
        put(folder + "/file", "x");
        FileEngine engine;
        BatchView view = wait(engine, engine.download("test", { pick("big.bin") }, folder + "/file/inside", "big.bin"));
        QCOMPARE(view.failed, 1);
        QCOMPARE(view.problem, "local_write");
    }

    void uploads()
    {
        QString folder = target("send");
        QDir().mkpath(m_Root + "/inbox");
        put(folder + "/movie.bin", noise(21 << 20, 9));
        put(folder + "/zero.bin", {});
        put(folder + "/pack/inner/deep.txt", "deep");
        put(folder + "/pack/a.txt", "a");
        QDir().mkpath(m_Root + "/inbox/pack");
        put(m_Root + "/inbox/zero.bin", "old");
        control(WireQuery().add("cuts", 3));
        FileEngine engine;
        BatchView view = wait(engine, engine.upload("test", { folder + "/movie.bin", folder + "/zero.bin", folder + "/pack" }, "D:\\inbox", "3"));
        QCOMPARE(view.state, BatchView::Finished);
        QCOMPARE(view.problem, QString());
        QCOMPARE(view.ready, 4);
        QCOMPARE(hash(m_Root + "/inbox/movie.bin"), hash(folder + "/movie.bin"));
        QCOMPARE(QFileInfo(m_Root + "/inbox/zero (2).bin").size(), 0);
        QCOMPARE(QFileInfo(m_Root + "/inbox/zero.bin").size(), 3);
        QCOMPARE(hash(m_Root + "/inbox/pack (2)/inner/deep.txt"), hash(folder + "/pack/inner/deep.txt"));
        QVERIFY(QDir(m_Root + "/inbox/pack").isEmpty());
        QVERIFY(QDir(m_Root + "/inbox").entryList({ "*.sending" }, QDir::Files | QDir::Hidden).isEmpty());
    }

    void cancelledUpload()
    {
        QString folder = target("send");
        put(folder + "/movie.bin", noise(21 << 20, 9));
        control(WireQuery().add("delay", 150));
        FileEngine engine;
        int id = engine.upload("test", { folder + "/movie.bin" }, "D:\\inbox", "1");
        QTRY_VERIFY_WITH_TIMEOUT(engine.look().value(0).moved > (9 << 20), 20000);
        engine.cancel(id);
        QTRY_VERIFY_WITH_TIMEOUT(QDir(m_Root + "/inbox").entryList({ "*.sending" }, QDir::Files | QDir::Hidden).isEmpty(), 8000);
        QVERIFY(!QFileInfo::exists(m_Root + "/inbox/movie (2).bin"));
    }

    void slowerWhileStreaming()
    {
        FileEngine engine;
        engine.setStreaming(true);
        QElapsedTimer clock;
        clock.start();
        engine.download("test", { pick("big.bin") }, target("streaming"), "big.bin");
        QTest::qWait(2500);
        qint64 moved = engine.look().value(0).moved;
        QVERIFY(moved > (4 << 20));
        QVERIFY(moved < (14 << 20));
        QCOMPARE(control({}).value("most").toInt(), 2);
        engine.setStreaming(false);
        QCOMPARE(wait(engine, engine.look().value(0).id).state, BatchView::Finished);
    }

    void randomSeeks()
    {
        QByteArray whole = noise(60 << 20, 1);
        control(WireQuery().add("cuts", 12).add("delay", 4));
        auto stream = std::make_shared<FileStream>("test", "D:\\big.bin", whole.size());
        FileDevice device(stream);
        QCOMPARE(device.size(), whole.size());
        QRandomGenerator random(7);
        QByteArray buffer(300000, Qt::Uninitialized);
        for (int round = 0; round < 160; round++) {
            qint64 at = random.bounded(qint64(0), whole.size());
            QVERIFY(device.seek(at));
            int reads = random.bounded(1, 6);
            for (int i = 0; i < reads && !device.atEnd(); i++) {
                qint64 most = random.bounded(1, int(buffer.size()));
                qint64 count = device.read(buffer.data(), most);
                QVERIFY(count > 0);
                QVERIFY(memcmp(buffer.constData(), whole.constData() + at, count) == 0);
                at += count;
                QCOMPARE(device.pos(), at);
            }
        }
        QVERIFY(device.seek(whole.size()));
        QVERIFY(device.atEnd());
        QVERIFY(stream->kept() <= FileStream::MOST_KEPT + FileStream::AHEAD);
        QCOMPARE(stream->problem(), QString());
    }

    void steadyReading()
    {
        QByteArray whole = noise(60 << 20, 1);
        control(WireQuery().add("rate", 10 << 20).add("delay", 30));
        auto stream = std::make_shared<FileStream>("test", "D:\\big.bin", -1);
        FileDevice device(stream);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray buffer(32768, Qt::Uninitialized);
        qint64 count;
        while ((count = device.read(buffer.data(), buffer.size())) > 0) {
            hash.addData(QByteArray::fromRawData(buffer.constData(), count));
        }
        QCOMPARE(hash.result(), QCryptographicHash::hash(whole, QCryptographicHash::Sha256));
        QVERIFY(stream->fetched() < whole.size() + (4 << 20));
        QVERIFY(control({}).value("most").toInt() >= 3);
    }

    void closeEndsReading()
    {
        control(WireQuery().add("delay", 3000));
        auto stream = std::make_shared<FileStream>("test", "D:\\big.bin", 60 << 20);
        FileDevice device(stream);
        qint64 result = 5;
        QThread *reader = QThread::create([&]() {
            char byte;
            result = device.read(&byte, 1);
        });
        reader->start();
        QTest::qWait(200);
        QElapsedTimer clock;
        clock.start();
        stream->close();
        QVERIFY(reader->wait(1000));
        delete reader;
        QCOMPARE(result, -1);
        QVERIFY(clock.elapsed() < 100);
        stream.reset();
        QVERIFY(clock.elapsed() < 3000);
    }

    void missingStream()
    {
        FileStream stream("test", "D:\\nothing.mp4", 1000);
        char byte;
        QCOMPARE(stream.read(0, &byte, 1), -1);
        QCOMPARE(stream.problem(), "not_found");
    }
};

QTEST_GUILESS_MAIN(FilesTest)
#include "filestest.moc"
