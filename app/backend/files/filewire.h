#pragma once

#include "filelinks.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSslSocket>

#include <functional>
#include <memory>

using WireFields = QList<QPair<QByteArray, QByteArray>>;

struct WireQuery
{
    QByteArray text;

    WireQuery &add(const char *name, const QString &value);
    WireQuery &add(const char *name, qint64 value);
};

struct WireAnswer
{
    int status = 0;
    qint64 length = -1;
    QHash<QByteArray, QByteArray> fields;

    QByteArray field(const char *name) const
    {
        return fields.value(name);
    }
};

class FileWire
{
public:
    enum Fault
    {
        Fine,
        Cancelled,
        Unreachable,
        WrongPc,
        Dropped,
    };

    FileWire() = default;
    ~FileWire();

    FileWire(const FileWire &) = delete;
    FileWire &operator=(const FileWire &) = delete;

    bool ask(const PcLink &link, const FileTokenPtr &token, const char *method, const char *route,
             const WireQuery &query, const WireFields &fields = {}, const QByteArray &body = {},
             const std::function<void(qint64)> &sent = {}, bool fresh = false);

    const WireAnswer &answer() const
    {
        return m_Answer;
    }

    qint64 read(char *target, qint64 most);
    QByteArray readAll(qint64 limit);
    void finish();
    void drop();

    Fault fault() const
    {
        return m_Fault;
    }

    QString problem(const QByteArray &body) const;
    static QString faultCode(Fault fault);

private:
    bool connectTo(const PcLink &link);
    bool sendAll(const QByteArray &head, const QByteArray &body, const std::function<void(qint64)> &sent);
    bool readHead();
    bool awaitData(int patience);
    bool fail(Fault fault);

    std::unique_ptr<QSslSocket> m_Socket;
    PcLink m_Link;
    FileTokenPtr m_Token;
    QElapsedTimer m_Idle;
    WireAnswer m_Answer;
    qint64 m_Left = 0;
    bool m_Closing = false;
    Fault m_Fault = Fine;
};

struct FileCallResult
{
    int status = 0;
    QString problem;
    QByteArray body;
    QByteArray type;

    bool ok() const
    {
        return problem.isEmpty();
    }

    QJsonObject json() const;
};

FileCallResult fileCall(FileWire &wire, const PcLink &link, const FileTokenPtr &token, const char *method,
                        const char *route, const WireQuery &query, const QByteArray &body = {},
                        const std::function<void(qint64)> &sent = {});
