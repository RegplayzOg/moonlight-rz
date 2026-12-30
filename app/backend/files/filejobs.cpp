#include "filejobs.h"

#include "filecaller.h"
#include "filepaths.h"
#include "filewords.h"

#include <QJsonArray>
#include <QJsonDocument>

static constexpr int MOST_PATHS = 5000;

FileJobs::FileJobs(QObject *parent)
    : QObject(parent)
{
    m_Timer.setSingleShot(true);
    m_Timer.setInterval(350);
    connect(&m_Timer, &QTimer::timeout, this, &FileJobs::poll);
}

QString FileJobs::text() const
{
    if (!m_Working) {
        return {};
    }
    QString words = m_Op == QLatin1String("copy") ? tr("Copying") : m_Op == QLatin1String("move") ? tr("Moving") : tr("Deleting");
    if (m_Paths.size() == 1) {
        return words + ' ' + FilePaths::name(m_Paths.first());
    }
    return m_Of > 1 ? tr("%1 %2 of %3").arg(words).arg(qMin(m_At + 1, m_Of)).arg(m_Of) : words;
}

double FileJobs::progress() const
{
    return m_Of > 0 ? double(m_At) / m_Of : 0;
}

int FileJobs::heldCount() const
{
    return int(m_Held.size());
}

bool FileJobs::heldMove() const
{
    return m_HeldMove;
}

QString FileJobs::heldText() const
{
    if (m_Held.isEmpty()) {
        return {};
    }
    QString what = m_Held.size() == 1 ? FilePaths::name(m_Held.first()) : tr("%1 items").arg(m_Held.size());
    return m_HeldMove ? tr("Ready to move %1").arg(what) : tr("Ready to copy %1").arg(what);
}

QString FileJobs::heldUuid() const
{
    return m_HeldUuid;
}

QString FileJobs::heldFrom() const
{
    return m_Held.isEmpty() ? QString() : FilePaths::parent(m_Held.first());
}

void FileJobs::hold(const QString &uuid, const QStringList &paths, bool move)
{
    m_HeldUuid = uuid;
    m_Held = paths;
    m_HeldMove = move;
    emit heldChanged();
}

void FileJobs::letGo()
{
    if (!m_Held.isEmpty()) {
        m_Held.clear();
        emit heldChanged();
    }
}

void FileJobs::paste(const QString &uuid, const QString &folder)
{
    if (m_Working || m_Held.isEmpty() || uuid != m_HeldUuid) {
        return;
    }
    QStringList paths = m_Held;
    if (m_HeldMove) {
        letGo();
    }
    start(uuid, m_HeldMove ? QStringLiteral("move") : QStringLiteral("copy"), paths, folder);
}

void FileJobs::remove(const QString &uuid, const QStringList &paths, bool erase)
{
    if (!m_Working && !paths.isEmpty()) {
        start(uuid, erase ? QStringLiteral("erase") : QStringLiteral("trash"), paths, {});
    }
}

void FileJobs::start(const QString &uuid, const QString &op, const QStringList &paths, const QString &folder)
{
    m_Working = true;
    m_Uuid = uuid;
    m_Op = op;
    m_Paths = paths.mid(0, MOST_PATHS);
    m_Rest = paths.mid(MOST_PATHS);
    m_Folder = folder;
    m_Id.clear();
    m_At = 0;
    m_Of = int(m_Paths.size());
    m_Misses = 0;
    m_Stopping = false;
    emit changed();

    QJsonObject asked { { "op", op }, { "paths", QJsonArray::fromStringList(m_Paths) } };
    if (!folder.isEmpty()) {
        asked["dest"] = folder;
    }
    QByteArray body = QJsonDocument(asked).toJson(QJsonDocument::Compact);
    PcLink link = FileLinks::get()->link(uuid);
    auto result = std::make_shared<FileCallResult>();
    FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        *result = fileCall(wire, link, token, "POST", "job", {}, body);
    }, [this, result]() {
        if (!result->ok()) {
            end(result->problem);
            return;
        }
        take({}, result->json());
    });
}

void FileJobs::take(const QString &problem, const QJsonObject &told)
{
    if (!problem.isEmpty()) {
        if (++m_Misses > 20 || !FileWords::isNetwork(problem)) {
            end(problem);
            return;
        }
        m_Timer.start(1000);
        return;
    }
    m_Misses = 0;
    m_Id = told.value("id").isString() ? told.value("id").toString() : QString::number(told.value("id").toInteger());
    m_At = told.value("at").toInt();
    m_Of = qMax(1, told.value("of").toInt(m_Of));
    if (told.value("done").toBool()) {
        end(told.value("error").toString());
        return;
    }
    emit changed();
    if (m_Stopping) {
        cancel();
    }
    m_Timer.start(350);
}

void FileJobs::poll()
{
    PcLink link = FileLinks::get()->link(m_Uuid);
    QString id = m_Id;
    auto result = std::make_shared<FileCallResult>();
    FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        *result = fileCall(wire, link, token, "GET", "job", WireQuery().add("id", id));
    }, [this, result]() {
        if (m_Working) {
            take(result->problem, result->json());
        }
    });
}

void FileJobs::cancel()
{
    if (!m_Working) {
        return;
    }
    m_Stopping = true;
    if (m_Id.isEmpty()) {
        return;
    }
    PcLink link = FileLinks::get()->link(m_Uuid);
    QString id = m_Id;
    FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        fileCall(wire, link, token, "POST", "job-cancel", WireQuery().add("id", id));
    }, []() {});
}

void FileJobs::end(const QString &problem)
{
    if (problem.isEmpty() && !m_Rest.isEmpty() && !m_Stopping) {
        start(QString(m_Uuid), QString(m_Op), QStringList(m_Rest), QString(m_Folder));
        return;
    }
    QString op = m_Op;
    QString uuid = m_Uuid;
    QStringList paths = m_Paths;
    m_Working = false;
    m_Timer.stop();
    m_Paths.clear();
    emit changed();
    if (problem == QLatin1String("no_recycle_bin")) {
        emit noRecycleBin(uuid, paths);
        emit finished(uuid, op, 0, {});
        return;
    }
    if (op == QLatin1String("trash") || op == QLatin1String("erase")) {
        for (const QString &path : m_Held) {
            if (paths.contains(path)) {
                letGo();
                break;
            }
        }
    }
    emit finished(uuid, op, int(paths.size()), problem == QLatin1String("cancelled") ? QString() : problem);
}
