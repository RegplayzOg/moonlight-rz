#include "filewire.h"

#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QTimer>
#include <QUrl>

static constexpr int CONNECT_LIMIT_MS = 7000;
static constexpr int STALL_LIMIT_MS = 20000;
static constexpr int ANSWER_LIMIT_MS = 45000;
static constexpr int IDLE_LIMIT_MS = 3500;
static constexpr int TICK_MS = 50;
static constexpr qint64 HEAD_LIMIT = 64 * 1024;
static constexpr qint64 PIECE = 256 * 1024;

WireQuery &WireQuery::add(const char *name, const QString &value)
{
    text += text.isEmpty() ? '?' : '&';
    text += name;
    text += '=';
    text += QUrl::toPercentEncoding(value);
    return *this;
}

WireQuery &WireQuery::add(const char *name, qint64 value)
{
    return add(name, QString::number(value));
}

FileWire::~FileWire()
{
    drop();
}

bool FileWire::fail(Fault fault)
{
    m_Fault = m_Token && m_Token->off() ? Cancelled : fault;
    drop();
    return false;
}

void FileWire::drop()
{
    m_Left = 0;
    if (m_Socket) {
        m_Socket->disconnect();
        m_Socket->abort();
        m_Socket.reset();
    }
}

bool FileWire::connectTo(const PcLink &link)
{
    drop();
    m_Link = link;
    if (!link.usable()) {
        return fail(Unreachable);
    }

    m_Socket = std::make_unique<QSslSocket>();
    m_Socket->setProxy(QNetworkProxy::NoProxy);
    QSslConfiguration config = FileLinks::get()->identity();
    config.setPeerVerifyMode(QSslSocket::QueryPeer);
    m_Socket->setSslConfiguration(config);

    QElapsedTimer clock;
    clock.start();
    {
        QEventLoop loop;
        QTimer tick;
        QObject::connect(&tick, &QTimer::timeout, &loop, [&]() {
            if (m_Token->off() || clock.elapsed() > CONNECT_LIMIT_MS) {
                loop.quit();
            }
        });
        QObject::connect(m_Socket.get(), &QSslSocket::encrypted, &loop, &QEventLoop::quit);
        QObject::connect(m_Socket.get(), &QSslSocket::errorOccurred, &loop, &QEventLoop::quit, Qt::QueuedConnection);
        tick.start(TICK_MS);
        m_Socket->connectToHostEncrypted(link.host, link.port);
        if (!m_Socket->isEncrypted()) {
            loop.exec();
        }
    }

    if (!m_Socket->isEncrypted() || m_Token->off()) {
        return fail(Unreachable);
    }
    if (m_Socket->peerCertificate() != link.certificate) {
        return fail(WrongPc);
    }

    m_Socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
    m_Socket->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
    m_Socket->setReadBufferSize(2 * PIECE);
    return true;
}

bool FileWire::sendAll(const QByteArray &head, const QByteArray &body, const std::function<void(qint64)> &sent)
{
    if (m_Socket->write(head) != head.size()) {
        return false;
    }

    qint64 at = 0;
    QElapsedTimer still;
    still.start();
    for (;;) {
        while (at < body.size() && m_Socket->bytesToWrite() + m_Socket->encryptedBytesToWrite() < PIECE) {
            qint64 count = m_Socket->write(body.constData() + at, qMin<qint64>(PIECE, body.size() - at));
            if (count <= 0) {
                return false;
            }
            at += count;
            if (sent) {
                sent(at);
            }
        }
        if (at >= body.size() && m_Socket->bytesToWrite() + m_Socket->encryptedBytesToWrite() == 0) {
            return true;
        }
        if (m_Token->off()) {
            return false;
        }
        if (m_Socket->waitForBytesWritten(TICK_MS)) {
            still.restart();
        }
        else if (m_Socket->state() != QAbstractSocket::ConnectedState || still.elapsed() > STALL_LIMIT_MS) {
            return false;
        }
        if (m_Socket->bytesAvailable() > 0 && at < body.size()) {
            m_Closing = true;
            return true;
        }
    }
}

bool FileWire::awaitData(int patience)
{
    QElapsedTimer still;
    still.start();
    while (m_Socket->bytesAvailable() == 0) {
        if (m_Token->off()) {
            return false;
        }
        if (!m_Socket->waitForReadyRead(TICK_MS) && m_Socket->bytesAvailable() == 0) {
            if (m_Socket->state() != QAbstractSocket::ConnectedState || still.elapsed() > patience) {
                return false;
            }
        }
    }
    return true;
}

bool FileWire::readHead()
{
    m_Answer = {};
    qint64 taken = 0;
    bool first = true;
    for (;;) {
        while (!m_Socket->canReadLine()) {
            if (m_Socket->bytesAvailable() > HEAD_LIMIT) {
                return false;
            }
            qint64 before = m_Socket->bytesAvailable();
            QElapsedTimer still;
            still.start();
            while (m_Socket->bytesAvailable() == before) {
                if (m_Token->off()) {
                    return false;
                }
                if (!m_Socket->waitForReadyRead(TICK_MS) && m_Socket->bytesAvailable() == before
                        && (m_Socket->state() != QAbstractSocket::ConnectedState || still.elapsed() > ANSWER_LIMIT_MS)) {
                    return false;
                }
            }
        }

        QByteArray line = m_Socket->readLine();
        taken += line.size();
        if (taken > HEAD_LIMIT) {
            return false;
        }
        line = line.trimmed();
        if (first) {
            QList<QByteArray> words = line.split(' ');
            if (words.size() < 2 || !words[0].startsWith("HTTP/1.")) {
                return false;
            }
            m_Answer.status = words[1].toInt();
            first = false;
            continue;
        }
        if (line.isEmpty()) {
            if (m_Answer.status == 100) {
                first = true;
                continue;
            }
            break;
        }
        qsizetype colon = line.indexOf(':');
        if (colon > 0) {
            m_Answer.fields.insert(line.left(colon).toLower(), line.mid(colon + 1).trimmed());
        }
    }

    bool known = false;
    m_Answer.length = m_Answer.field("content-length").toLongLong(&known);
    if (!known) {
        m_Answer.length = -1;
        m_Closing = true;
    }
    if (m_Answer.field("connection").toLower() == "close") {
        m_Closing = true;
    }
    if (m_Answer.field("transfer-encoding").toLower().contains("chunked")) {
        return false;
    }
    m_Left = m_Answer.length;
    return true;
}

bool FileWire::ask(const PcLink &link, const FileTokenPtr &token, const char *method, const char *route,
                   const WireQuery &query, const WireFields &fields, const QByteArray &body,
                   const std::function<void(qint64)> &sent, bool fresh)
{
    m_Fault = Fine;
    m_Token = token;

    QByteArray head = QByteArray(method) + " /files/" + route + query.text + " HTTP/1.1\r\nHost: ";
    head += link.host.contains(':') ? '[' + link.host.toUtf8() + ']' : link.host.toUtf8();
    head += ':' + QByteArray::number(link.port) + "\r\n";
    for (const auto &field : fields) {
        head += field.first + ": " + field.second + "\r\n";
    }
    if (qstrcmp(method, "GET") != 0) {
        head += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    }
    head += "\r\n";

    for (int round = 0; round < 2; round++) {
        if (token->off()) {
            return fail(Cancelled);
        }
        if (m_Socket && m_Left != 0) {
            drop();
        }
        if (m_Socket && !fresh) {
            m_Socket->waitForReadyRead(0);
        }
        bool reused = !fresh && m_Socket && m_Link.sameRoute(link) && m_Idle.isValid()
                && m_Idle.elapsed() < IDLE_LIMIT_MS && m_Socket->bytesAvailable() == 0
                && m_Socket->state() == QAbstractSocket::ConnectedState;
        if (!reused && !connectTo(link)) {
            return false;
        }

        m_Closing = false;
        bool written = sendAll(head, body, sent);
        if (written || (m_Socket && m_Socket->bytesAvailable() > 0)) {
            if (readHead()) {
                return true;
            }
        }
        if (!reused || token->off()) {
            return fail(Dropped);
        }
        fresh = true;
    }
    return fail(Dropped);
}

qint64 FileWire::read(char *target, qint64 most)
{
    if (!m_Socket || m_Left == 0) {
        return 0;
    }
    if (m_Socket->bytesAvailable() == 0 && !awaitData(STALL_LIMIT_MS)) {
        if (m_Left < 0 && !m_Token->off() && m_Socket->state() != QAbstractSocket::ConnectedState) {
            drop();
            return 0;
        }
        fail(Dropped);
        return -1;
    }

    qint64 count = m_Socket->read(target, m_Left > 0 ? qMin(most, m_Left) : most);
    if (count <= 0) {
        fail(Dropped);
        return -1;
    }
    if (m_Left > 0) {
        m_Left -= count;
    }
    return count;
}

QByteArray FileWire::readAll(qint64 limit)
{
    QByteArray all;
    if (m_Left > 0) {
        if (m_Left > limit) {
            fail(Dropped);
            return {};
        }
        all.reserve(m_Left);
    }
    char piece[16 * 1024];
    for (;;) {
        qint64 count = read(piece, sizeof(piece));
        if (count < 0) {
            return {};
        }
        if (count == 0) {
            break;
        }
        all.append(piece, count);
        if (all.size() > limit) {
            fail(Dropped);
            return {};
        }
    }
    finish();
    return all;
}

void FileWire::finish()
{
    if (m_Closing || m_Left != 0) {
        drop();
        return;
    }
    m_Idle.start();
}

QString FileWire::faultCode(Fault fault)
{
    switch (fault) {
    case Fine:
        return {};
    case Cancelled:
        return QStringLiteral("cancelled");
    case WrongPc:
        return QStringLiteral("wrong_pc");
    default:
        return QStringLiteral("lost");
    }
}

QString FileWire::problem(const QByteArray &body) const
{
    if (m_Fault != Fine) {
        return faultCode(m_Fault);
    }
    if (m_Answer.status >= 200 && m_Answer.status < 300) {
        return {};
    }

    QByteArray type = m_Answer.field("content-type");
    if (type.startsWith("application/json")) {
        QString code = QJsonDocument::fromJson(body).object().value("error").toString();
        if (!code.isEmpty()) {
            return code == QLatin1String("no_route") ? QStringLiteral("no_files") : code;
        }
    }
    if (body.contains("status_code=\"401\"")) {
        return QStringLiteral("not_paired");
    }
    if (m_Answer.status == 401) {
        return QStringLiteral("no_permission");
    }
    if (m_Answer.status == 404) {
        return QStringLiteral("no_files");
    }
    return QStringLiteral("failed");
}

QJsonObject FileCallResult::json() const
{
    return QJsonDocument::fromJson(body).object();
}

FileCallResult fileCall(FileWire &wire, const PcLink &link, const FileTokenPtr &token, const char *method,
                        const char *route, const WireQuery &query, const QByteArray &body,
                        const std::function<void(qint64)> &sent)
{
    FileCallResult result;
    bool careful = qstrcmp(method, "GET") != 0 && qstrcmp(route, "upload") != 0;
    if (!wire.ask(link, token, method, route, query, {}, body, sent, careful)) {
        result.problem = FileWire::faultCode(wire.fault());
        return result;
    }

    result.status = wire.answer().status;
    result.type = wire.answer().field("content-type");
    result.body = wire.readAll(64 * 1024 * 1024);
    result.problem = wire.problem(result.body);
    if (result.ok() && result.body.startsWith("<")) {
        result.problem = result.body.contains("status_code=\"401\"") ? QStringLiteral("not_paired") : QStringLiteral("no_files");
    }
    return result;
}
