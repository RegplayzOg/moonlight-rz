#include "clipboardsync.h"
#include "cliptext.h"

#include <Limelight.h>

#include <QCoreApplication>
#include <QDebug>
#include <QMessageAuthenticationCode>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QSslError>
#include <QTimer>

#include <algorithm>

static QString translate(const char* text)
{
    return QCoreApplication::translate("ClipboardSync", text);
}

bool ClipboardSync::claimPermissionNotice(const QString& hostId)
{
    static QMutex lock;
    static QSet<QString> shown;

    QMutexLocker locker(&lock);
    if (shown.contains(hostId)) {
        return false;
    }

    shown.insert(hostId);
    return true;
}

QString ClipboardSync::permissionNotice()
{
    return translate("Allow Clipboard Set and Clipboard Read for this device in Apollo's web page.");
}

ClipboardSync::ClipboardSync(Config config, std::unique_ptr<ClipboardBackend> backend, PasteGate::SendKey send)
    : m_Config(std::move(config)),
      m_Backend(std::move(backend)),
      m_Gate(this, std::move(send),
             [this]() { return m_Clock.elapsed(); },
             [this](int delay) { m_Config.post(PostGate, delay); }),
      m_Thread(new QThread()),
      m_Context(new QObject()),
      m_UseWl(m_Config.useWl)
{
    m_Clock.start();
    m_PushPaused = !(m_Config.permissions & PermissionSet);
    m_PullPaused = !(m_Config.permissions & PermissionRead);
    m_Context->moveToThread(m_Thread);
}

ClipboardSync::~ClipboardSync()
{
    finish();
}

void ClipboardSync::start()
{
    m_Started = true;
    m_Thread->setObjectName("Clipboard Sync");
    m_Thread->start();

    if (m_PushPaused || m_PullPaused) {
        QMutexLocker locker(&m_Lock);
        permissionNoticeLocked();
    }

    bool useWl = m_UseWl;
    setReading(useWl);

    QMetaObject::invokeMethod(m_Context, [this, useWl]() {
        m_Nam = new QNetworkAccessManager(m_Context);
        m_Nam->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
        m_Timer = new QTimer(m_Context);
        m_Timer->setSingleShot(true);
        m_Timer->setTimerType(Qt::PreciseTimer);
        QObject::connect(m_Timer, &QTimer::timeout, m_Context, [this]() { pump(); });

        if (useWl) {
            WlBackend::Callbacks callbacks;
            callbacks.reading = [this](bool reading) { setReading(reading); };
            callbacks.read = [this](const ClipRead& read) { applyLocal(read); };
            callbacks.failed = [this]() {
                {
                    QMutexLocker locker(&m_Lock);
                    m_UseWl = false;
                    m_CheckLocal = true;
                }
                qInfo() << "Clipboard: wl-paste watcher unavailable";
                m_Config.post(PostService, 0);
            };
            m_Wl = std::make_unique<WlBackend>(m_Context, std::move(callbacks));
            m_Wl->start();
        }

        pump();
    }, Qt::QueuedConnection);

    checkLocal();
}

void ClipboardSync::focusChanged(bool focused)
{
    if (m_Stopped) {
        return;
    }

    {
        QMutexLocker locker(&m_Lock);
        qint64 now = m_Clock.elapsed();
        m_Focused = focused;

        if (!focused) {
            m_NextPull = now;
        }
        else {
            if (m_PendingGeneration != 0 && m_PendingSince < 0) {
                m_PendingSince = now;
            }

            if ((m_PushPaused || m_PullPaused) && now >= m_PermissionRetryAt) {
                m_PermissionRetryAt = now + m_Config.timing.permissionRetryMs;
                m_PushPaused = false;
                m_PullPaused = false;
                m_NextPull = now;
            }
        }
    }

    if (focused) {
        m_ReadRetries = 0;
        checkLocal();
        applyRemote();
        QMetaObject::invokeMethod(m_Context, [this]() {
            if (m_Wl != nullptr) {
                m_Wl->recheck();
            }
        }, Qt::QueuedConnection);
    }
    else {
        m_Gate.flush();
    }

    wake();
}

void ClipboardSync::localChanged()
{
    if (!m_Stopped) {
        m_ReadRetries = 0;
        checkLocal();
        wake();
    }
}

void ClipboardSync::service()
{
    if (m_Stopped) {
        return;
    }

    bool check = m_RetryPending;
    m_RetryPending = false;
    {
        QMutexLocker locker(&m_Lock);
        check = check || m_CheckLocal;
    }

    if (check) {
        checkLocal();
    }
    applyRemote();
    showNotices();
    m_Gate.poll();
    wake();
}

void ClipboardSync::gateEvent()
{
    if (!m_Stopped) {
        m_Gate.poll();
    }
}

void ClipboardSync::key(short keyCode, char action, char modifiers, char flags)
{
    m_Gate.key(keyCode, action, modifiers, flags);

    int vk = keyCode & 0xFF;
    if (action == KEY_ACTION_DOWN && (modifiers & MODIFIER_CTRL) && !(modifiers & MODIFIER_ALT) &&
            (vk == 0x43 || vk == 0x58 || vk == 0x2D)) {
        {
            QMutexLocker locker(&m_Lock);
            qint64 now = m_Clock.elapsed();
            if (m_Mode == Mode::Stock) {
                m_Hints.append(now + 400);
            }
            else {
                m_Hints.append({now + 150, now + 400, now + 900});
            }
        }
        wake();
    }
}

void ClipboardSync::flush()
{
    m_Gate.flush();
}

void ClipboardSync::mouseReleased()
{
    {
        QMutexLocker locker(&m_Lock);
        qint64 now = m_Clock.elapsed();
        if (m_Mode == Mode::Stock) {
            if (now - m_LastMouseHint < 3000) {
                return;
            }
            m_LastMouseHint = now;
        }
        m_Hints.append(now + 400);
    }
    wake();
}

bool ClipboardSync::checkLocal()
{
    {
        QMutexLocker locker(&m_Lock);
        if (m_UseWl || !m_Backend->canAccess(m_Focused)) {
            return false;
        }
        m_CheckLocal = false;
    }

    ClipRead read = m_Backend->read();
    if (read.status == ClipRead::Busy || (read.status == ClipRead::Empty && m_ReadRetries < EmptyRetries)) {
        if (!m_RetryPending) {
            bool quick = m_ReadRetries < BusyRetries;
            m_ReadRetries++;
            m_RetryPending = true;
            setReading(quick);
            m_Config.post(PostService, quick ? 100 : 1000);
        }
        return false;
    }

    if (read.status == ClipRead::Empty) {
        read.status = ClipRead::NotText;
    }
    else {
        m_ReadRetries = 0;
    }

    if (read.status != ClipRead::Unchanged) {
        applyLocal(read);
    }
    setReading(false);
    return true;
}

void ClipboardSync::applyLocal(const ClipRead& read)
{
    QByteArray text;
    bool tooLarge = read.status == ClipRead::TooLarge;
    bool usable = false;

    if (read.status == ClipRead::Text) {
        text = ClipText::canonical(read.text).toUtf8();
        tooLarge = text.size() > ClipText::ClientCap;
        usable = !tooLarge && !text.isEmpty();
    }
    else if (read.status == ClipRead::Busy || read.status == ClipRead::Unchanged) {
        QMutexLocker locker(&m_Lock);
        if (read.status == ClipRead::Busy && m_UseWl && !m_LocalKnown) {
            m_LocalKnown = true;
            m_Baseline = true;
        }
        return;
    }

    QByteArray hash = text.isEmpty() ? QByteArray() : ClipText::hash(text);
    QByteArray marker = usable ? markerFor(text) : QByteArray();
    bool save = false;

    {
        QMutexLocker locker(&m_Lock);
        qint64 now = m_Clock.elapsed();
        bool first = !m_FirstReadDone;
        bool own = read.origin == ClipRead::Own ||
                (usable && now < m_OwnUntil && hash == m_OwnHash);
        m_FirstReadDone = true;
        if (first) {
            m_NextPull = now;
        }

        if (own) {
            m_LocalKnown = true;
            m_LocalSeen = hash;
            m_OwnUntil = 0;
        }
        else if (!usable) {
            bool changed = first || read.origin == ClipRead::Change || hash != m_LocalSeen;
            m_LocalKnown = true;
            if (changed) {
                m_LocalSeen = hash;
                m_Baseline = m_Baseline || m_PendingGeneration != 0;
                m_PendingGeneration = 0;
                m_PendingText.clear();
                m_LastRemote.clear();
                m_HasRemote = false;
                if (tooLarge) {
                    noticeLocked(translate("The copied text is too large to sync."));
                }
            }
        }
        else if (first && !m_Config.marker.isEmpty() && marker == m_Config.marker) {
            m_LocalKnown = true;
            m_LocalSeen = hash;
        }
        else if (!first && read.origin == ClipRead::Recheck && hash == m_LocalSeen) {
            m_LocalKnown = true;
        }
        else {
            m_LocalKnown = true;
            m_LocalSeen = hash;
            m_LastRemote.clear();
            m_HasRemote = false;

            if (hash == m_HostHash && m_PostingGeneration == 0) {
                m_PendingGeneration = 0;
                m_PendingText.clear();
                m_NextPull = now;
                save = true;
            }
            else {
                m_PendingGeneration = ++m_LocalGeneration;
                m_PendingText = text;
                m_PendingSince = (!m_UseWl || m_Focused) ? now : -1;
            }
        }
    }

    if (save && m_Config.saveMarker) {
        m_Config.saveMarker(marker);
    }

    settleGate();
    wake();
}

void ClipboardSync::applyRemote()
{
    {
        QMutexLocker locker(&m_Lock);
        if (!m_HasRemote || m_UseWl || !m_Backend->canAccess(m_Focused)) {
            return;
        }
    }

    if (!checkLocal()) {
        return;
    }

    QString text;
    QByteArray previous;
    {
        QMutexLocker locker(&m_Lock);
        if (!takeRemoteLocked(text, previous)) {
            return;
        }
        m_LastRemote = text;
    }

    remoteWritten(m_Backend->write(text), text, previous);
}

bool ClipboardSync::takeRemoteLocked(QString& text, QByteArray& previous)
{
    if (!m_HasRemote) {
        return false;
    }

    m_HasRemote = false;
    if (m_PendingGeneration != 0 && !m_PushPaused) {
        m_Token.clear();
        m_HostHash.clear();
        m_StockHash.clear();
        return false;
    }

    text = m_Remote;
    previous = m_LocalSeen;
    m_LocalSeen = ClipText::hash(text.toUtf8());
    return true;
}

void ClipboardSync::remoteWritten(bool ok, const QString& text, const QByteArray& previous)
{
    if (ok) {
        if (m_Config.saveMarker) {
            m_Config.saveMarker(markerFor(text.toUtf8()));
        }
        return;
    }

    QMutexLocker locker(&m_Lock);
    m_Token.clear();
    m_HostHash.clear();
    m_StockHash.clear();
    m_LastRemote.clear();
    if (m_LocalSeen == ClipText::hash(text.toUtf8())) {
        m_LocalSeen = previous;
    }
}

QByteArray ClipboardSync::markerFor(const QByteArray& utf8) const
{
    return QMessageAuthenticationCode::hash(utf8, m_Config.markerKey, QCryptographicHash::Sha256);
}

void ClipboardSync::showNotices()
{
    QStringList notices;
    {
        QMutexLocker locker(&m_Lock);
        notices.swap(m_Notices);
    }

    qint64 now = m_Clock.elapsed();
    if (!notices.isEmpty()) {
        if (m_Config.notice) {
            m_Config.notice(notices.last());
        }
        m_NoticeUntil = now + m_Config.timing.noticeMs;
        m_Config.post(PostService, m_Config.timing.noticeMs + 50);
    }
    else if (m_NoticeUntil != 0 && now >= m_NoticeUntil) {
        m_NoticeUntil = 0;
        if (m_Config.notice) {
            m_Config.notice(QString());
        }
    }
}

void ClipboardSync::setReading(bool reading)
{
    {
        QMutexLocker locker(&m_Lock);
        if (m_Reading == reading) {
            return;
        }
        m_Reading = reading;
    }

    if (!reading) {
        settleGate();
    }
}

void ClipboardSync::settleGate()
{
    if (m_GateActive.exchange(false)) {
        m_Config.post(PostGate, 0);
    }
}

bool ClipboardSync::beginGate(quint64 lastGated, quint64& generation, qsizetype& bytes)
{
    {
        QMutexLocker locker(&m_Lock);
        if (m_Stopping || m_Off || m_PushPaused) {
            return false;
        }

        if (!m_Reading && (m_PendingGeneration == 0 || m_PendingGeneration == lastGated)) {
            return false;
        }

        generation = m_PendingGeneration == lastGated ? 0 : m_PendingGeneration;
        bytes = m_PendingText.size();
        m_RetryAt = 0;
        m_SettledGeneration = 0;
        m_GateActive = true;
    }

    wake();
    return true;
}

bool ClipboardSync::holdGate(quint64& generation, qsizetype& bytes)
{
    QMutexLocker locker(&m_Lock);

    if (m_Reading) {
        m_GateActive = true;
        return true;
    }

    if (m_Off || m_PushPaused || m_PendingGeneration == 0) {
        return false;
    }

    if (generation == 0) {
        generation = m_PendingGeneration;
        bytes = m_PendingText.size();
    }

    if (m_SettledGeneration >= generation) {
        return false;
    }

    m_GateActive = true;
    return true;
}

void ClipboardSync::wake()
{
    if (m_Started) {
        QMetaObject::invokeMethod(m_Context, [this]() { pump(); }, Qt::QueuedConnection);
    }
}

void ClipboardSync::pump()
{
    bool push = false;
    bool pull = false;
    bool idleFinal = false;
    bool expired = false;
    qint64 next = -1;

    {
        QMutexLocker locker(&m_Lock);
        if (m_Quit || m_Busy || m_Timer == nullptr) {
            return;
        }

        qint64 now = m_Clock.elapsed();

        if (m_PendingGeneration != 0 && m_PendingSince >= 0 &&
                now - m_PendingSince >= m_Config.timing.pushExpiryMs) {
            dropPushLocked(m_PendingGeneration);
            expired = true;
        }

        bool canPush = m_PendingGeneration != 0 && !m_PushPaused && (!m_UseWl || m_Focused);

        if (m_Off) {
            idleFinal = m_Stopping;
        }
        else if (now < m_RetryAt) {
            next = m_RetryAt;
            idleFinal = m_Stopping && next - now >= m_Config.timing.finalPullMs;
        }
        else if (canPush) {
            push = true;
        }
        else if (m_PullPaused) {
            idleFinal = m_Stopping;
        }
        else {
            bool hinted = std::any_of(m_Hints.cbegin(), m_Hints.cend(),
                                      [now](qint64 at) { return at <= now; });
            if (now >= m_NextPull || hinted) {
                pull = true;
                m_Hints.removeIf([now](qint64 at) { return at <= now; });
            }
            else if (!m_Stopping) {
                next = m_NextPull;
                for (qint64 at : std::as_const(m_Hints)) {
                    next = qMin(next, at);
                }
            }
        }

        if (m_PendingGeneration != 0 && m_PendingSince >= 0) {
            qint64 expiry = m_PendingSince + m_Config.timing.pushExpiryMs;
            next = next < 0 ? expiry : qMin(next, expiry);
        }

        if (push || pull) {
            m_Busy = true;
        }
        else if (next >= 0) {
            m_Timer->start((int)qMax<qint64>(1, next - now));
        }
    }

    if (expired) {
        settleGate();
    }

    if (push || pull) {
        m_Timer->stop();
        send(push);
    }
    else if (idleFinal) {
        releaseFinal();
    }
}

void ClipboardSync::send(bool push)
{
    QNetworkRequest request(m_Config.url);

    QSslConfiguration ssl = m_Config.ssl;
    ssl.setSslOption(QSsl::SslOptionDisableSessionTickets, true);
    ssl.setSslOption(QSsl::SslOptionDisableSessionSharing, true);
    ssl.setSslOption(QSsl::SslOptionDisableSessionPersistence, true);
    request.setSslConfiguration(ssl);

    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
#if QT_VERSION >= QT_VERSION_CHECK(6, 3, 0)
    request.setAttribute(QNetworkRequest::ConnectionCacheExpiryTimeoutSecondsAttribute, 4);
#endif
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("X-Clipboard-Version", "1");

    QByteArray body;
    {
        QMutexLocker locker(&m_Lock);
        if (push) {
            m_PostingGeneration = m_PendingGeneration;
            body = m_PendingText;
            m_PostingHash = ClipText::hash(body);
            m_PostingMarker = markerFor(body);
        }
        else {
            if (!m_Token.isEmpty()) {
                request.setRawHeader("X-Clipboard-Since", m_Token.toLatin1());
            }
            request.setRawHeader("X-Clipboard-Max", QByteArray::number(ClipText::ClientCap));
        }
    }

    if (push) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, "text/plain; charset=utf-8");
    }

    QNetworkReply* reply = push ? m_Nam->post(request, body) : m_Nam->get(request);
    m_Reply = reply;
    reply->setProperty("sent", body.size());

    QObject::connect(reply, &QNetworkReply::sslErrors, m_Context, [this, reply](const QList<QSslError>& errors) {
        if (m_Config.serverCert.isNull()) {
            return;
        }

        for (const QSslError& error : errors) {
            if (m_Config.serverCert != error.certificate()) {
                return;
            }
        }

        reply->ignoreSslErrors(errors);
    });

    auto* total = new QTimer(reply);
    total->setSingleShot(true);
    QObject::connect(total, &QTimer::timeout, reply, &QNetworkReply::abort);
    total->start(push ? m_Config.timing.postMs : m_Config.timing.getMs);

#if QT_VERSION >= QT_VERSION_CHECK(6, 3, 0)
    auto* connectTimer = new QTimer(reply);
    connectTimer->setSingleShot(true);
    QObject::connect(connectTimer, &QTimer::timeout, reply, &QNetworkReply::abort);
    QObject::connect(reply, &QNetworkReply::requestSent, connectTimer, &QTimer::stop);
    connectTimer->start(m_Config.timing.connectMs);
#endif

    QObject::connect(reply, &QNetworkReply::readyRead, m_Context, [reply]() {
        if (reply->bytesAvailable() > ClipText::RawCap && !reply->property("tooLarge").toBool()) {
            reply->setProperty("tooLarge", true);
            reply->abort();
        }
    });

    QObject::connect(reply, &QNetworkReply::finished, m_Context, [this, reply, push]() {
        completed(reply, push);
    }, Qt::QueuedConnection);
}

void ClipboardSync::completed(QNetworkReply* reply, bool push)
{
    if (reply != m_Reply) {
        return;
    }

    int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    bool tooLarge = reply->property("tooLarge").toBool();
    bool success = status >= 200 && status < 300;

    if (success && reply->error() != QNetworkReply::NoError && !tooLarge) {
        status = 0;
        success = false;
    }

    QByteArray body;
    if (reply->isOpen() && !tooLarge) {
        body = reply->readAll();
    }

    qint64 bytes = push ? reply->property("sent").toLongLong() : body.size();
    if (push || status != m_LoggedStatus || bytes != m_LoggedBytes) {
        qInfo() << "Clipboard" << (push ? "push:" : "pull:") << "status" << status << "bytes" << bytes;
    }
    if (!push) {
        m_LoggedStatus = status;
        m_LoggedBytes = bytes;
    }

    bool ok = false;
    {
        QMutexLocker locker(&m_Lock);
        if (status == 0) {
            backOffLocked();
        }
        else if (push) {
            ok = handlePush(reply, status, body);
        }
        else if (tooLarge) {
            if (reply->rawHeader("X-Clipboard-Version") == "1") {
                m_Mode = Mode::V1;
                m_Token = QString::fromLatin1(reply->rawHeader("X-Clipboard-Token"));
            }
            m_HasRemote = false;
            m_HostHash.clear();
            m_StockHash.clear();
            m_Baseline = false;
            m_LastBodySize = ClipText::RawCap;
            ok = true;
        }
        else {
            ok = handlePull(reply, status, body);
        }

        if (ok) {
            m_Refusals = 0;
            m_Failures = 0;
            m_BusyReplies = 0;
        }

        if (push) {
            m_SettledGeneration = m_PostingGeneration;
            m_PostingGeneration = 0;
        }
        else {
            qint64 interval = m_Mode != Mode::Stock ? m_Config.timing.pollMs :
                    m_LastBodySize > 32768 ? m_Config.timing.stockLargePollMs : m_Config.timing.stockPollMs;
            qint64 now = m_Clock.elapsed();
            m_NextPull = !ok && m_RetryAt > now ? m_RetryAt : now + interval;
        }
    }

    if (push && ok && m_Config.saveMarker) {
        m_Config.saveMarker(m_PostingMarker);
    }

    m_Reply = nullptr;
    reply->deleteLater();

    bool release = false;
    {
        QMutexLocker locker(&m_Lock);
        release = m_Stopping && (push ? !ok : m_PendingGeneration == 0 || m_PushPaused);
        if (m_Stopping && push && ok) {
            m_NextPull = m_Clock.elapsed();
        }
    }

    writeWl();
    settleGate();
    m_Config.post(PostService, 0);

    bool drop = !success;
    QMetaObject::invokeMethod(m_Context, [this, drop, release]() {
        if (drop && m_Nam != nullptr) {
            m_Nam->clearConnectionCache();
        }
        {
            QMutexLocker locker(&m_Lock);
            m_Busy = false;
        }
        if (release) {
            releaseFinal();
        }
        else {
            pump();
        }
    }, Qt::QueuedConnection);
}

static bool isUnauthorizedXml(const QByteArray& body)
{
    if (!body.startsWith("<?xml")) {
        return false;
    }

    QByteArray head = body.left(512);
    return head.contains("<root") && head.contains("status_code=\"401\"");
}

bool ClipboardSync::handlePush(QNetworkReply* reply, int status, const QByteArray& body)
{
    bool versioned = reply->rawHeader("X-Clipboard-Version") == "1";

    switch (status) {
    case 200:
        if (m_Mode != Mode::V1 && isUnauthorizedXml(body)) {
            m_Off = true;
            return false;
        }
        if (!body.isEmpty() || (m_Mode == Mode::V1 && !versioned)) {
            backOffLocked();
            return false;
        }
        if (versioned) {
            m_Mode = Mode::V1;
            QByteArray token = reply->rawHeader("X-Clipboard-Token");
            if (!token.isEmpty()) {
                m_Token = QString::fromLatin1(token);
            }
        }
        else {
            m_Mode = Mode::Stock;
        }
        m_HostHash = m_PostingHash;
        m_StockHash = m_PostingHash;
        m_Baseline = false;
        if (m_PendingGeneration == m_PostingGeneration) {
            m_PendingGeneration = 0;
            m_PendingText.clear();
        }
        return true;
    case 400:
    case 413:
        dropPushLocked(m_PostingGeneration);
        return false;
    case 401:
        m_PushPaused = true;
        permissionNoticeLocked();
        return false;
    case 403:
        refusedLocked();
        return false;
    case 404:
        m_Off = true;
        return false;
    case 503:
        if (++m_BusyReplies <= 3) {
            m_RetryAt = m_Clock.elapsed() + 200;
        }
        else {
            backOffLocked();
        }
        return false;
    default:
        backOffLocked();
        return false;
    }
}

bool ClipboardSync::handlePull(QNetworkReply* reply, int status, const QByteArray& body)
{
    bool versioned = reply->rawHeader("X-Clipboard-Version") == "1";
    QString token = QString::fromLatin1(reply->rawHeader("X-Clipboard-Token"));
    QByteArray state = reply->rawHeader("X-Clipboard-State");

    switch (status) {
    case 200:
        m_LastBodySize = body.size();
        if (versioned) {
            m_Mode = Mode::V1;
        }
        else if (m_Mode == Mode::V1) {
            backOffLocked();
            return false;
        }
        else {
            if (isUnauthorizedXml(body)) {
                m_Off = true;
                return false;
            }
            m_Mode = Mode::Stock;
            if (body.isEmpty()) {
                m_HostHash.clear();
                return true;
            }
        }
        {
            QString text = ClipText::canonical(QString::fromUtf8(body));
            if (text.isEmpty() || text.toUtf8().size() > ClipText::ClientCap) {
                m_HostHash.clear();
                m_StockHash.clear();
                m_Baseline = false;
            }
            else {
                remoteText(token, text);
            }
        }
        return true;
    case 204:
        if (versioned) {
            m_Mode = Mode::V1;
        }
        m_Baseline = false;
        if (state == "none" || state == "private") {
            m_Token = token;
            m_HostHash.clear();
            m_HasRemote = false;
            if (state == "private" && !m_PrivateNoticed) {
                m_PrivateNoticed = true;
                noticeLocked(translate("The PC clipboard holds private content that is not synced."));
            }
        }
        return true;
    case 413:
        m_Baseline = false;
        m_Token = token;
        m_HostHash.clear();
        m_HasRemote = false;
        if (!m_LargeHostNoticed) {
            m_LargeHostNoticed = true;
            noticeLocked(translate("The text on the PC clipboard is too large to sync."));
        }
        return true;
    case 400:
    case 404:
        m_Off = true;
        return false;
    case 401:
        m_PullPaused = true;
        permissionNoticeLocked();
        return false;
    case 403:
        refusedLocked();
        return false;
    case 503:
        if (++m_BusyReplies <= 3) {
            m_RetryAt = m_Clock.elapsed() + 200;
        }
        return false;
    default:
        backOffLocked();
        return false;
    }
}

void ClipboardSync::remoteText(const QString& token, const QString& text)
{
    if (!m_LocalKnown || (m_PendingGeneration != 0 && !m_PushPaused)) {
        return;
    }

    QByteArray utf8 = text.toUtf8();
    QByteArray hash = ClipText::hash(utf8);

    bool baseline = m_Baseline ||
            (m_PendingGeneration != 0 && m_Token.isEmpty() && m_HostHash.isEmpty());
    m_Baseline = false;

    if (m_Mode == Mode::Stock) {
        if (hash == m_HostHash) {
            return;
        }
        baseline = baseline || hash == m_StockHash;
        m_StockHash = hash;
    }

    m_Token = token;
    m_HostHash = hash;
    if (baseline) {
        return;
    }

    if (hash == m_LocalSeen) {
        m_HasRemote = false;
        return;
    }

    m_HasRemote = true;
    m_Remote = text;
}

void ClipboardSync::writeWl()
{
    if (m_Wl == nullptr) {
        return;
    }

    QString text;
    QByteArray previous;
    {
        QMutexLocker locker(&m_Lock);
        if (!m_UseWl || !takeRemoteLocked(text, previous)) {
            return;
        }

        m_OwnHash = m_LocalSeen;
        m_OwnUntil = m_Clock.elapsed() + 2000;
    }

    m_Wl->write(text, [this, text, previous](bool ok) {
        remoteWritten(ok, text, previous);
    });
}

void ClipboardSync::backOffLocked()
{
    int seconds = m_Failures >= 4 ? 15 : 1 << m_Failures;
    m_Failures++;
    m_RetryAt = m_Clock.elapsed() + seconds * 1000;
}

void ClipboardSync::refusedLocked()
{
    static const int delays[] = {500, 1000, 2000};
    int delay = m_Refusals < 3 ? delays[m_Refusals] : 10000;
    m_Refusals++;
    m_RetryAt = m_Clock.elapsed() + delay;
}

void ClipboardSync::dropPushLocked(quint64 generation)
{
    m_SettledGeneration = generation;
    if (m_PendingGeneration == generation) {
        m_PendingGeneration = 0;
        m_PendingText.clear();
        m_Baseline = true;
    }
}

void ClipboardSync::noticeLocked(const QString& text)
{
    m_Notices.append(text);
    m_Config.post(PostService, 0);
}

void ClipboardSync::permissionNoticeLocked()
{
    if (claimPermissionNotice(m_Config.hostId)) {
        noticeLocked(permissionNotice());
    }
}

void ClipboardSync::releaseFinal()
{
    m_Final.release();
}

void ClipboardSync::stop(bool abnormal)
{
    if (m_Stopped) {
        return;
    }

    checkLocal();
    applyRemote();
    m_Gate.close();
    m_Stopped = true;
    m_WantFinal = !abnormal;

    {
        QMutexLocker locker(&m_Lock);
        if (m_Backend->canAccess(m_Focused)) {
            m_Unchanged = m_Backend->unchangedCheck();
        }
        m_Stopping = true;
        m_Hints.clear();
        m_NextPull = m_Clock.elapsed();
        m_Quit = abnormal;
    }

    wake();
}

void ClipboardSync::finish()
{
    if (m_Finished) {
        return;
    }
    m_Finished = true;

    if (m_Started) {
        if (m_WantFinal) {
            m_Final.tryAcquire(1, m_Config.timing.finalPullMs);
        }

        {
            QMutexLocker locker(&m_Lock);
            m_Quit = true;
        }

        QMetaObject::invokeMethod(m_Context, [this]() { shutdown(); }, Qt::BlockingQueuedConnection);
        m_Thread->quit();
        m_Thread->wait();

        QString text = m_HasRemote ? m_Remote : m_LastRemote;
        if (!m_UseWl && !text.isEmpty() && m_Config.restore && m_Unchanged) {
            if (m_HasRemote && m_Config.saveMarker) {
                m_Config.saveMarker(markerFor(text.toUtf8()));
            }
            m_Config.restore(text, m_Unchanged);
        }
    }

    delete m_Context;
    m_Context = nullptr;

    if (m_Thread->thread() == QThread::currentThread()) {
        delete m_Thread;
    }
    else {
        m_Thread->deleteLater();
    }
    m_Thread = nullptr;
}

void ClipboardSync::shutdown()
{
    if (m_Reply != nullptr) {
        QObject::disconnect(m_Reply, nullptr, m_Context, nullptr);
        m_Reply->abort();
        delete m_Reply;
        m_Reply = nullptr;
    }

    m_Wl.reset();

    delete m_Timer;
    m_Timer = nullptr;
    delete m_Nam;
    m_Nam = nullptr;
}
