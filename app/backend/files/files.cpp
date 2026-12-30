#include "files.h"

#include "filebrowser.h"
#include "filecaller.h"
#include "fileitem.h"
#include "filememory.h"
#include "filepaths.h"
#include "filetext.h"
#include "filethumbs.h"
#include "filewords.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QProcess>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QThread>
#include <QThreadPool>
#include <QUrl>

#include <cstdio>
#include <memory>

#ifdef HAVE_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#endif

static Files *s_Files = nullptr;

Files::Files(QObject *parent)
    : QObject(parent)
{
    s_Files = this;
    m_Transfers = new FileTransfers(this);
    m_Jobs = new FileJobs(this);
    m_Opener = new FileOpener(this);
    m_Opener->watch(m_Transfers);
    m_Player = new FilePlayer(this);
    connect(FileLinks::get(), &FileLinks::removed, this, [this](const QString &uuid) {
        FileMemory::forgetPc(uuid);
        if (m_Player->uuid() == uuid) {
            m_Player->close();
        }
    });
    QThreadPool::globalInstance()->start([]() {
        FileOpener::cleanUp();
    });
}

Files *Files::get()
{
    if (!s_Files) {
        new Files(QCoreApplication::instance());
    }
    return s_Files;
}

bool Files::started()
{
    return s_Files != nullptr;
}

void Files::registerTypes()
{
    qmlRegisterSingletonType<Files>("Files", 1, 0, "Files", [](QQmlEngine *, QJSEngine *) -> QObject * {
        QQmlEngine::setObjectOwnership(Files::get(), QQmlEngine::CppOwnership);
        return Files::get();
    });
    qmlRegisterType<FileBrowser>("Files", 1, 0, "FileBrowser");
    qmlRegisterType<FileText>("Files", 1, 0, "FileText");
    qmlRegisterUncreatableType<FileListModel>("Files", 1, 0, "FileListModel", QStringLiteral("made by FileBrowser"));
    qmlRegisterUncreatableType<FileTransfers>("Files", 1, 0, "FileTransfers", QStringLiteral("use Files.transfers"));
    qmlRegisterUncreatableType<FileJobs>("Files", 1, 0, "FileJobs", QStringLiteral("use Files.jobs"));
    qmlRegisterUncreatableType<FileOpener>("Files", 1, 0, "FileOpener", QStringLiteral("use Files.opener"));
    qmlRegisterUncreatableType<FilePlayer>("Files", 1, 0, "FilePlayer", QStringLiteral("use Files.player"));
}

void Files::addPictures(QQmlEngine *engine)
{
    engine->addImageProvider(QStringLiteral("filethumbs"), new FileThumbProvider);
    engine->addImageProvider(QStringLiteral("filepictures"), new FilePictureProvider);
    engine->addImageProvider(QStringLiteral("filecover"), new FileCoverProvider);
}

static int tell(const QString &words, int code)
{
    fprintf(code == 0 ? stdout : stderr, "%s\n", qPrintable(words));
    fflush(code == 0 ? stdout : stderr);
    return code;
}

int Files::check(const QString &clip)
{
    if (!FilePlayer::available()) {
        return tell(QStringLiteral("built without the player"), 3);
    }
    QFileInfo info(clip);
    if (!info.isFile()) {
        return tell(QStringLiteral("no clip at ") + clip, 4);
    }

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("filesAvailable"), true);
    addPictures(&engine);
    QStringList wrong;
    const QStringList parts = QDir(QStringLiteral(":/gui/files")).entryList({ QStringLiteral("*.qml") });
    for (const QString &part : parts) {
#if QT_VERSION < QT_VERSION_CHECK(6, 3, 0)
        if (part == QLatin1String("FolderPickers.qml")) {
            continue;
        }
#endif
        QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/gui/files/") + part));
        if (!component.isReady()) {
            wrong.append(part + ' ' + component.errorString().trimmed());
        }
    }
    if (!wrong.isEmpty()) {
        return tell(wrong.join('\n'), 5);
    }

    QQuickWindow window;
    window.resize(640, 360);
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/gui/files/VideoSurface.qml")));
    std::unique_ptr<QObject> surface(component.create());
    auto *item = qobject_cast<QQuickItem *>(surface.get());
    if (!item) {
        return tell(component.errorString(), 5);
    }
    item->setParentItem(window.contentItem());
    item->setSize(QSizeF(640, 360));

    FilePlayer::setSilent(true);
    FilePlayer player;
    player.setPicture(item->property("sink").value<QObject *>());
    player.open({}, { QVariantMap { { "path", info.absoluteFilePath() }, { "name", info.fileName() }, { "size", double(info.size()) } } }, 0, true);

    QElapsedTimer clock;
    clock.start();
    while (clock.elapsed() < 25000 && player.problem().isEmpty() && (player.frames() < 3 || player.position() < 400)) {
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 50);
        QThread::msleep(5);
    }
    QString words = QStringLiteral("%1 frames, position %2 ms, %3").arg(player.frames()).arg(player.position())
                    .arg(player.problem().isEmpty() ? QStringLiteral("no problem") : player.problem());
    int code = player.frames() >= 3 && player.position() >= 400 && player.problem().isEmpty() ? 0 : 6;
    player.close();
    player.dropPicture(item->property("sink").value<QObject *>());
    return tell(words, code);
}

QString Files::downloadFolder() const
{
    QString chosen = FileMemory::value("folder", QString()).toString();
    if (!chosen.isEmpty() && QFileInfo(chosen).isDir()) {
        return chosen;
    }
    QString folder = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    return folder.isEmpty() ? QDir::homePath() : folder;
}

void Files::setDownloadFolder(const QUrl &folder)
{
    if (folder.isLocalFile()) {
        FileMemory::setValue("folder", folder.toLocalFile());
        emit downloadFolderChanged();
    }
}

QString Files::downloadFolderName() const
{
    QString folder = downloadFolder();
    QString name = QFileInfo(folder).fileName();
    return name.isEmpty() ? QDir::toNativeSeparators(folder) : name;
}

void Files::showInFolder(const QString &path) const
{
    QFileInfo info(path);
    if (path.isEmpty()) {
        return;
    }
    if (!info.exists()) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
        return;
    }
#if defined(Q_OS_WIN)
    QProcess process;
    process.setProgram(QStringLiteral("explorer.exe"));
    process.setNativeArguments(QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(info.absoluteFilePath())));
    process.startDetached();
#elif defined(Q_OS_MACOS)
    QProcess::startDetached(QStringLiteral("open"), { QStringLiteral("-R"), info.absoluteFilePath() });
#else
#ifdef HAVE_DBUS
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.FileManager1"),
                                                       QStringLiteral("/org/freedesktop/FileManager1"),
                                                       QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
    call << QStringList { QUrl::fromLocalFile(info.absoluteFilePath()).toString(QUrl::FullyEncoded) } << QString();
    if (QDBusConnection::sessionBus().call(call, QDBus::Block, 1500).type() == QDBusMessage::ReplyMessage) {
        return;
    }
#endif
    QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
#endif
}

void Files::setStreaming(bool streaming)
{
    if (streaming) {
        m_Player->close();
        emit streamStarting();
    }
    m_Transfers->setStreaming(streaming);
}

void Files::halt()
{
    if (m_Halted) {
        return;
    }
    m_Halted = true;
    m_Player->close();
    m_Transfers->halt();
    FileThumbs::get()->halt();
    FileCaller::get()->halt();
}

QFont Files::numbers(const QFont &base, int size) const
{
    QFont font(base);
    font.setPixelSize(size);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    font.setFeature("tnum", 1);
#endif
    return font;
}

QString Files::clock(double milliseconds, bool hours) const
{
    return FileWords::clock(qint64(milliseconds), hours);
}

QString Files::problemTitle(const QString &code) const
{
    return code == QLatin1String("cant_play") ? tr("This can't be played here") : FileWords::problemTitle(code);
}

QString Files::problemText(const QString &code, const QString &pcName) const
{
    return code == QLatin1String("cant_play") ? tr("Open it with another program, or play it on %1.").arg(pcName)
                                              : FileWords::problemText(code, pcName);
}

bool Files::canRetry(const QString &code) const
{
    return code != QLatin1String("cant_play") && FileWords::canRetry(code);
}

int Files::way(const QString &path) const
{
    return FileKind::way(FilePaths::name(path), false);
}

bool Files::neverStarts(const QString &path) const
{
    return FileKind::neverStart(path);
}

static FilePictureId pictureId(const QString &uuid, const QVariantMap &item)
{
    return { uuid, item.value("path").toString(), item.value("size").toLongLong(), item.value("modified").toLongLong() };
}

QString Files::pictureUrl(const QString &uuid, const QVariantMap &item) const
{
    return item.isEmpty() ? QString() : QStringLiteral("image://filepictures/") + pictureId(uuid, item).text();
}

QString Files::thumbUrl(const QString &uuid, const QVariantMap &item) const
{
    return item.isEmpty() ? QString() : QStringLiteral("image://filethumbs/") + pictureId(uuid, item).text();
}

bool Files::moves(const QString &path) const
{
    return FilePaths::extension(path) == QLatin1String("gif");
}

void Files::copyText(const QString &text) const
{
    QGuiApplication::clipboard()->setText(text);
}

QVariant Files::setting(const QString &name, const QVariant &otherwise) const
{
    return FileMemory::value(name.toLatin1().constData(), otherwise);
}

void Files::setSetting(const QString &name, const QVariant &value) const
{
    FileMemory::setValue(name.toLatin1().constData(), value);
}
