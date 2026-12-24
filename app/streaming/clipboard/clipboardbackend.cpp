#include "clipboardbackend.h"
#include "cliptext.h"

#include <QElapsedTimer>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

#include "SDL_compat.h"

#ifdef Q_OS_WIN32
#include <Windows.h>
#endif

#ifdef Q_OS_LINUX
#include <signal.h>
#include <sys/prctl.h>
#endif

bool SdlBackend::canAccess(bool focused) const
{
    const char* driver = SDL_GetCurrentVideoDriver();
    return focused || driver == nullptr || strcmp(driver, "wayland") != 0;
}

ClipRead SdlBackend::read()
{
    ClipRead result;

#ifdef Q_OS_WIN32
    DWORD sequence = GetClipboardSequenceNumber();
    if (sequence != 0 && sequence == m_SeenSequence) {
        return result;
    }

    HWND owner = GetClipboardOwner();
    if (owner != nullptr && IsHungAppWindow(owner)) {
        result.status = ClipRead::Busy;
        return result;
    }

    if (sequence != 0) {
        result.origin = sequence == m_OwnSequence ? ClipRead::Own : ClipRead::Change;
    }

    static const UINT excluded = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    if (IsClipboardFormatAvailable(excluded)) {
        m_SeenSequence = sequence;
        result.status = ClipRead::Private;
        return result;
    }
    else if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        m_SeenSequence = sequence;
        result.status = ClipRead::NotText;
        return result;
    }
#endif

    result.status = ClipRead::Empty;
    if (SDL_HasClipboardText()) {
        char* text = SDL_GetClipboardText();
        if (text != nullptr) {
            if (*text != 0) {
                result.status = ClipRead::Text;
                result.text = QString::fromUtf8(text);
#ifdef Q_OS_WIN32
                m_SeenSequence = sequence;
#endif
            }
            SDL_free(text);
        }
    }

    return result;
}

bool SdlBackend::write(const QString& text)
{
    if (SDL_SetClipboardText(text.toUtf8().constData()) != 0) {
        return false;
    }

#ifdef Q_OS_WIN32
    m_OwnSequence = m_SeenSequence = GetClipboardSequenceNumber();
#endif

    return true;
}

std::function<bool()> SdlBackend::unchangedCheck() const
{
#ifdef Q_OS_WIN32
    DWORD sequence = GetClipboardSequenceNumber();
    return [sequence]() {
        return GetClipboardSequenceNumber() == sequence;
    };
#else
    return []() {
        return true;
    };
#endif
}

bool WlBackend::available()
{
    return !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") &&
            !QStandardPaths::findExecutable("wl-copy").isEmpty() &&
            !QStandardPaths::findExecutable("wl-paste").isEmpty();
}

WlBackend::WlBackend(QObject* context, Callbacks callbacks)
    : m_Context(context),
      m_Callbacks(std::move(callbacks)),
      m_Paste(QStandardPaths::findExecutable("wl-paste")),
      m_Copy(QStandardPaths::findExecutable("wl-copy"))
{
}

WlBackend::~WlBackend()
{
    stop();
}

void WlBackend::start()
{
    m_Retry = new QTimer(m_Context);
    m_Retry->setSingleShot(true);
    QObject::connect(m_Retry, &QTimer::timeout, m_Context, [this]() { readClipboard(); });

    m_Watcher = new QProcess(m_Context);
    m_Watcher->setStandardErrorFile(QProcess::nullDevice());
#ifdef Q_OS_LINUX
    m_Watcher->setChildProcessModifier([]() {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
    });
#endif

    QObject::connect(m_Watcher, &QProcess::readyReadStandardOutput, m_Context, [this]() {
        if (m_Ready && takeEvents()) {
            m_Attempt = 0;
            readClipboard();
        }
    });
    QObject::connect(m_Watcher, &QProcess::finished, m_Context, [this]() {
        if (m_Ready && !m_Stopped) {
            m_Ready = false;
            m_Retry->stop();
            m_Callbacks.reading(false);
            m_Callbacks.failed();
        }
    });

    m_Watcher->start(m_Paste, {"--watch", "echo"});

    QTimer::singleShot(ProbeMs, m_Context, [this]() {
        if (m_Stopped) {
            return;
        }
        else if (m_Watcher->state() != QProcess::Running) {
            m_Callbacks.reading(false);
            m_Callbacks.failed();
            return;
        }

        takeEvents();
        m_Ready = true;
        readClipboard();
    });
}

void WlBackend::recheck()
{
    if (m_Ready && m_Attempt != 0) {
        m_Attempt = 0;
        readClipboard();
    }
}

bool WlBackend::takeEvents()
{
    qsizetype events = m_Watcher->readAllStandardOutput().count('\n');
    if (events == 0) {
        return false;
    }

    m_Changed = m_Changed || m_InitialSeen || events > 1;
    m_InitialSeen = true;
    return true;
}

WlBackend::Run WlBackend::run(const QStringList& arguments, qsizetype cap, QByteArray& output)
{
    QProcess process;
    process.setStandardInputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(m_Paste, arguments);

    QElapsedTimer timer;
    timer.start();

    Run result = Run::Ok;
    while (process.state() != QProcess::NotRunning) {
        if (timer.elapsed() >= ReadMs) {
            result = Run::TimedOut;
            break;
        }

        process.waitForReadyRead(20);
        output += process.readAllStandardOutput();
        if (output.size() > cap) {
            result = Run::TooLarge;
            break;
        }
    }

    if (result != Run::Ok) {
        process.kill();
        process.waitForFinished(200);
        return result;
    }

    output += process.readAllStandardOutput();
    if (output.size() > cap) {
        return Run::TooLarge;
    }

    if (process.error() == QProcess::FailedToStart ||
            process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        return Run::Failed;
    }

    return Run::Ok;
}

void WlBackend::readClipboard()
{
    ClipRead result;
    result.origin = m_Changed ? ClipRead::Change : ClipRead::Recheck;

    m_Retry->stop();
    if (m_Attempt < SlowAttempt) {
        m_Callbacks.reading(true);
    }

    QByteArray types;
    Run listed = run({"--list-types"}, 65536, types);
    if (listed == Run::TimedOut) {
        result.status = ClipRead::Busy;
    }
    else if (listed != Run::Ok) {
        result.status = ClipRead::NotText;
    }
    else {
        const QList<QByteArray> offered = types.split('\n');
        if (offered.contains("x-kde-passwordManagerHint")) {
            result.status = ClipRead::Private;
        }
        else {
            result.status = ClipRead::NotText;
            for (const char* type : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain"}) {
                if (!offered.contains(type)) {
                    continue;
                }

                QByteArray data;
                Run fetched = run({"--no-newline", "--type", type}, ClipText::RawCap, data);
                if (fetched == Run::TooLarge) {
                    result.status = ClipRead::TooLarge;
                }
                else if (fetched != Run::Ok) {
                    result.status = ClipRead::Busy;
                }
                else if (!data.isEmpty()) {
                    result.status = ClipRead::Text;
                    result.text = QString::fromUtf8(data);
                }
                break;
            }
        }
    }

    if (result.status == ClipRead::Busy) {
        m_Attempt = qMin(m_Attempt + 1, SlowAttempt);
        m_Retry->start(RetryMs[m_Attempt - 1]);
        if (m_Attempt == SlowAttempt) {
            m_Callbacks.read(result);
            m_Callbacks.reading(false);
        }
        return;
    }

    m_Attempt = 0;
    m_Changed = false;
    m_Callbacks.read(result);
    m_Callbacks.reading(false);
}

void WlBackend::write(const QString& text, std::function<void(bool)> done)
{
    QProcess* process = new QProcess(m_Context);
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    m_Writers.append(process);

    auto finish = [this, process, done](bool ok) {
        if (m_Writers.removeOne(process)) {
            process->deleteLater();
            done(ok);
        }
    };

    QObject::connect(process, &QProcess::finished, m_Context, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit && code == 0);
    });
    QObject::connect(process, &QProcess::errorOccurred, m_Context, [finish](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            finish(false);
        }
    });

    process->start(m_Copy, {"--type", "text/plain"});
    process->write(text.toUtf8());
    process->closeWriteChannel();
}

void WlBackend::stop()
{
    if (m_Stopped) {
        return;
    }
    m_Stopped = true;
    m_Ready = false;

    delete m_Retry;
    m_Retry = nullptr;

    if (m_Watcher != nullptr) {
        m_Watcher->terminate();
        if (!m_Watcher->waitForFinished(200)) {
            m_Watcher->kill();
            m_Watcher->waitForFinished(200);
        }
        delete m_Watcher;
        m_Watcher = nullptr;
    }

    const QList<QProcess*> writers = m_Writers;
    for (QProcess* writer : writers) {
        writer->waitForFinished(WriteExitMs);
    }
    qDeleteAll(m_Writers);
    m_Writers.clear();
}
