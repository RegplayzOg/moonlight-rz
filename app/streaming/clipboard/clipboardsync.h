#pragma once

#include "clipboardbackend.h"
#include "pastegate.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QSemaphore>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QStringList>
#include <QThread>
#include <QUrl>

#include <atomic>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class ClipboardSync : public PasteSource
{
public:
    static constexpr qint64 PermissionSet = 0x10000;
    static constexpr qint64 PermissionRead = 0x20000;

    enum Post {
        PostService,
        PostGate
    };

    struct Timing {
        int pollMs = 1000;
        int stockPollMs = 3000;
        int stockLargePollMs = 20000;
        int connectMs = 3000;
        int getMs = 4000;
        int postMs = 8000;
        int pushExpiryMs = 30000;
        int permissionRetryMs = 30000;
        int finalPullMs = 300;
        int noticeMs = 5000;
    };

    struct Config {
        QUrl url;
        QString hostId;
        QSslConfiguration ssl;
        QSslCertificate serverCert;
        qint64 permissions = 0;
        QByteArray markerKey;
        QByteArray marker;
        std::function<void(const QByteArray&)> saveMarker;
        std::function<void(Post, int)> post;
        std::function<void(const QString&)> notice;
        std::function<void(const QString&, std::function<bool()>)> restore;
        bool useWl = false;
        Timing timing;
    };

    static bool claimPermissionNotice(const QString& hostId);

    static QString permissionNotice();

    ClipboardSync(Config config, std::unique_ptr<ClipboardBackend> backend, PasteGate::SendKey send);

    ~ClipboardSync() override;

    void start();

    void focusChanged(bool focused);

    void localChanged();

    void service();

    void gateEvent();

    void key(short keyCode, char action, char modifiers, char flags);

    void flush();

    void mouseReleased();

    void stop(bool abnormal);

    void finish();

    bool beginGate(quint64 lastGated, quint64& generation, qsizetype& bytes) override;

    bool holdGate(quint64& generation, qsizetype& bytes) override;

private:
    enum class Mode {
        Undecided,
        V1,
        Stock
    };

    static constexpr int EmptyRetries = 2;
    static constexpr int BusyRetries = 10;

    bool checkLocal();

    void applyRemote();

    bool takeRemoteLocked(QString& text, QByteArray& previous);

    void remoteWritten(bool ok, const QString& text, const QByteArray& previous);

    QByteArray markerFor(const QByteArray& utf8) const;

    void writeWl();

    void applyLocal(const ClipRead& read);

    void showNotices();

    void setReading(bool reading);

    void wake();

    void pump();

    void send(bool push);

    void completed(QNetworkReply* reply, bool push);

    bool handlePush(QNetworkReply* reply, int status, const QByteArray& body);

    bool handlePull(QNetworkReply* reply, int status, const QByteArray& body);

    void remoteText(const QString& token, const QString& text);

    void backOffLocked();

    void refusedLocked();

    void dropPushLocked(quint64 generation);

    void noticeLocked(const QString& text);

    void permissionNoticeLocked();

    void releaseFinal();

    void settleGate();

    void shutdown();

    Config m_Config;
    std::unique_ptr<ClipboardBackend> m_Backend;
    PasteGate m_Gate;
    QElapsedTimer m_Clock;

    QThread* m_Thread;
    QObject* m_Context;
    QNetworkAccessManager* m_Nam = nullptr;
    QNetworkReply* m_Reply = nullptr;
    QTimer* m_Timer = nullptr;
    std::unique_ptr<WlBackend> m_Wl;
    int m_LoggedStatus = -1;
    qint64 m_LoggedBytes = -1;
    QSemaphore m_Final;
    std::atomic<bool> m_GateActive{false};

    bool m_Started = false;
    bool m_Stopped = false;
    bool m_Finished = false;
    bool m_WantFinal = false;
    int m_ReadRetries = 0;
    bool m_RetryPending = false;
    qint64 m_NoticeUntil = 0;
    std::function<bool()> m_Unchanged;

    QMutex m_Lock;
    bool m_UseWl;
    bool m_Quit = false;
    bool m_Stopping = false;
    bool m_Busy = false;
    bool m_Focused = false;
    bool m_Reading = false;
    bool m_CheckLocal = false;
    bool m_LocalKnown = false;
    bool m_FirstReadDone = false;
    QByteArray m_HostHash;
    QByteArray m_LocalSeen;
    quint64 m_LocalGeneration = 0;
    quint64 m_PendingGeneration = 0;
    quint64 m_PostingGeneration = 0;
    quint64 m_SettledGeneration = 0;
    QByteArray m_PendingText;
    QByteArray m_PostingHash;
    QByteArray m_PostingMarker;
    QByteArray m_StockHash;
    bool m_Baseline = false;
    qint64 m_PendingSince = -1;
    QString m_Token;
    Mode m_Mode = Mode::Undecided;
    bool m_PushPaused = false;
    bool m_PullPaused = false;
    bool m_Off = false;
    qint64 m_RetryAt = 0;
    qint64 m_PermissionRetryAt = 0;
    int m_Refusals = 0;
    int m_Failures = 0;
    int m_BusyReplies = 0;
    qint64 m_NextPull = 0;
    QList<qint64> m_Hints;
    qint64 m_LastMouseHint = -3000;
    qsizetype m_LastBodySize = 0;
    bool m_HasRemote = false;
    QString m_Remote;
    QString m_LastRemote;
    QByteArray m_OwnHash;
    qint64 m_OwnUntil = 0;
    bool m_PrivateNoticed = false;
    bool m_LargeHostNoticed = false;
    QStringList m_Notices;
};
