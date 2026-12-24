#pragma once

#include <QList>
#include <QString>

#include <functional>

class QObject;
class QProcess;
class QTimer;

struct ClipRead
{
    enum Status {
        Unchanged,
        Busy,
        Empty,
        Text,
        TooLarge,
        NotText,
        Private
    };

    enum Origin {
        Own,
        Recheck,
        Change
    };

    Status status = Unchanged;
    Origin origin = Recheck;
    QString text;
};

class ClipboardBackend
{
public:
    virtual ~ClipboardBackend() = default;

    virtual bool canAccess(bool focused) const = 0;

    virtual ClipRead read() = 0;

    virtual bool write(const QString& text) = 0;

    virtual std::function<bool()> unchangedCheck() const = 0;
};

class SdlBackend : public ClipboardBackend
{
public:
    bool canAccess(bool focused) const override;

    ClipRead read() override;

    bool write(const QString& text) override;

    std::function<bool()> unchangedCheck() const override;

#ifdef Q_OS_WIN32
private:
    quint32 m_SeenSequence = 0;
    quint32 m_OwnSequence = 0;
#endif
};

class WlBackend
{
public:
    struct Callbacks {
        std::function<void(bool)> reading;
        std::function<void(const ClipRead&)> read;
        std::function<void()> failed;
    };

    static constexpr int ProbeMs = 500;
    static constexpr int ReadMs = 500;
    static constexpr int WriteExitMs = 1000;
    static constexpr int RetryMs[] = {200, 500, 1000, 5000};
    static constexpr int SlowAttempt = 4;

    static bool available();

    WlBackend(QObject* context, Callbacks callbacks);

    ~WlBackend();

    void start();

    void recheck();

    void write(const QString& text, std::function<void(bool)> done);

    void stop();

private:
    enum class Run {
        Ok,
        Failed,
        TimedOut,
        TooLarge
    };

    Run run(const QStringList& arguments, qsizetype cap, QByteArray& output);

    bool takeEvents();

    void readClipboard();

    QObject* m_Context;
    Callbacks m_Callbacks;
    QString m_Paste;
    QString m_Copy;
    QProcess* m_Watcher = nullptr;
    QList<QProcess*> m_Writers;
    QTimer* m_Retry = nullptr;
    int m_Attempt = 0;
    bool m_InitialSeen = false;
    bool m_Changed = false;
    bool m_Ready = false;
    bool m_Stopped = false;
};
