#include "filetransfers.h"

#include "filememory.h"
#include "filepaths.h"
#include "files.h"
#include "filewords.h"

#include <QFileInfo>

#include <algorithm>

static constexpr int SAVE_EVERY_MS = 5000;

FileTransfers::FileTransfers(QObject *parent)
    : QAbstractListModel(parent), m_Engine(std::make_unique<FileEngine>())
{
    m_Clock.start();
    m_Timer.setInterval(200);
    connect(&m_Timer, &QTimer::timeout, this, &FileTransfers::tick);
    connect(FileLinks::get(), &FileLinks::changed, this, [this](const QString &uuid) {
        if (m_Engine) {
            m_Engine->linkChanged(uuid);
            tick();
        }
    });
    m_Engine->restore(FileMemory::transfers());
    tick();
}

FileTransfers::~FileTransfers()
{
    halt();
}

void FileTransfers::halt()
{
    m_Timer.stop();
    if (m_Engine) {
        m_Engine->halt();
        save();
        m_Engine.reset();
    }
}

int FileTransfers::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_Rows.size());
}

double FileTransfers::part(const BatchView &view)
{
    if (view.state == BatchView::Finished && view.failed == 0) {
        return 1;
    }
    if (view.total <= 0) {
        return view.files > 0 ? double(view.ready) / view.files : 0;
    }
    return qBound(0.0, double(view.moved) / double(view.total), 1.0);
}

QString FileTransfers::words(const Row &row) const
{
    const BatchView &view = row.view;
    QString pc = FileLinks::get()->link(view.uuid).name;
    switch (view.state) {
    case BatchView::Waiting:
        return tr("Waiting for its turn");
    case BatchView::Reconnecting:
        return tr("Connection lost, trying again");
    case BatchView::Stuck:
        if (view.problem == QLatin1String("paused")) {
            return tr("Stopped at %1%").arg(int(part(view) * 100));
        }
        return FileWords::problemText(view.problem, pc);
    case BatchView::Finished:
        if (view.failed > 0) {
            return view.files > 1 ? tr("%1 of %2 didn't work. %3").arg(view.failed).arg(view.files).arg(FileWords::problemText(view.problem, pc))
                                  : FileWords::problemText(view.problem, pc);
        }
        return view.upload ? tr("Sent to %1").arg(FilePaths::name(view.place))
                           : tr("Saved in %1").arg(QFileInfo(view.place).fileName());
    default:
        break;
    }

    QStringList parts;
    if (view.files > 1) {
        parts.append(tr("%1 of %2").arg(qMin(view.ready + 1, view.files)).arg(view.files));
    }
    else if (view.total > 0) {
        parts.append(QStringLiteral("%1%").arg(int(part(view) * 100)));
    }
    QString speed = FileWords::speed(row.speed);
    if (!speed.isEmpty()) {
        parts.append(speed);
        if (!view.counting && m_Clock.elapsed() - row.startedAt > 1500) {
            parts.append(FileWords::timeLeft(qint64(double(view.total - view.moved) / row.speed)));
        }
    }
    return parts.isEmpty() ? tr("Starting") : parts.join(QStringLiteral(", "));
}

QVariant FileTransfers::data(const QModelIndex &index, int role) const
{
    if (index.row() < 0 || index.row() >= m_Rows.size()) {
        return {};
    }
    const Row &row = m_Rows[index.row()];
    const BatchView &view = row.view;
    switch (role) {
    case IdRole:
        return view.id;
    case TitleRole:
    case Qt::DisplayRole:
        return view.title;
    case UploadRole:
        return view.upload;
    case StateRole:
        return view.state == BatchView::Finished ? (view.failed > 0 ? QStringLiteral("failed") : QStringLiteral("done"))
             : view.state == BatchView::Stuck ? (view.problem == QLatin1String("paused") ? QStringLiteral("paused") : QStringLiteral("failed"))
             : view.state == BatchView::Waiting ? QStringLiteral("waiting") : QStringLiteral("running");
    case ProgressRole:
        return part(view);
    case CountingRole:
        return view.counting && !view.over();
    case DetailRole:
        return words(row);
    case ShowRole:
        return !view.upload && view.state == BatchView::Finished && !view.results.isEmpty();
    case RetryRole:
        return (view.state == BatchView::Stuck || (view.state == BatchView::Finished && view.failed > 0))
                && FileWords::canRetry(view.problem);
    case WordRole:
        return view.problem == QLatin1String("paused") ? tr("Continue") : tr("Try again");
    default:
        return {};
    }
}

QHash<int, QByteArray> FileTransfers::roleNames() const
{
    return {
        { IdRole, "batch" },
        { TitleRole, "title" },
        { UploadRole, "upload" },
        { StateRole, "phase" },
        { ProgressRole, "progress" },
        { CountingRole, "counting" },
        { DetailRole, "detail" },
        { ShowRole, "canShow" },
        { RetryRole, "canRetry" },
        { WordRole, "retryWord" },
    };
}

int FileTransfers::active() const
{
    int active = 0;
    for (const Row &row : m_Rows) {
        active += !row.view.over();
    }
    return active;
}

int FileTransfers::troubled() const
{
    int troubled = 0;
    for (const Row &row : m_Rows) {
        troubled += row.view.state == BatchView::Stuck || row.view.failed > 0;
    }
    return troubled;
}

QString FileTransfers::summary() const
{
    const Row *only = nullptr;
    int down = 0;
    int up = 0;
    for (const Row &row : m_Rows) {
        if (!row.view.over()) {
            only = &row;
            (row.view.upload ? up : down)++;
        }
    }
    if (down + up == 1) {
        return only->view.upload ? tr("Sending %1").arg(only->view.title) : tr("Downloading %1").arg(only->view.title);
    }
    if (down > 0 && up > 0) {
        return tr("%1 transfers").arg(down + up);
    }
    if (down + up > 0) {
        return up > 0 ? tr("Sending %1 times").arg(up) : tr("%1 downloads").arg(down);
    }
    if (m_Rows.isEmpty()) {
        return {};
    }
    if (m_Rows.size() == 1) {
        return m_Rows.first().view.title;
    }
    return troubled() > 0 ? tr("%1 need your attention").arg(troubled()) : tr("All done");
}

QString FileTransfers::detail() const
{
    double speed = 0;
    qint64 left = 0;
    int active = 0;
    const Row *only = nullptr;
    for (const Row &row : m_Rows) {
        if (!row.view.over()) {
            active++;
            only = &row;
            speed += row.speed;
            left += row.view.total - row.view.moved;
        }
    }
    if (active == 1) {
        return words(*only);
    }
    if (active > 1) {
        QString text = FileWords::speed(speed);
        return text.isEmpty() ? QString() : text + QStringLiteral(", ") + FileWords::timeLeft(qint64(double(left) / speed));
    }
    return m_Rows.size() == 1 ? words(m_Rows.first()) : QString();
}

double FileTransfers::progress() const
{
    double total = 0;
    double moved = 0;
    for (const Row &row : m_Rows) {
        if (!row.view.over()) {
            total += double(qMax<qint64>(1, row.view.total));
            moved += part(row.view) * double(qMax<qint64>(1, row.view.total));
        }
    }
    return total > 0 ? moved / total : 1;
}

int FileTransfers::onlyShown() const
{
    return m_Rows.size() == 1 && data(index(0), ShowRole).toBool() ? m_Rows.first().view.id : 0;
}

int FileTransfers::onlyStuck() const
{
    return m_Rows.size() == 1 && data(index(0), RetryRole).toBool() ? m_Rows.first().view.id : 0;
}

QString FileTransfers::onlyStuckWord() const
{
    return m_Rows.size() == 1 ? data(index(0), WordRole).toString() : QString();
}

bool FileTransfers::clearable() const
{
    return std::any_of(m_Rows.begin(), m_Rows.end(), [](const Row &row) {
        return row.view.state == BatchView::Finished;
    });
}

static QString titleFor(const QStringList &names)
{
    return names.size() == 1 ? names.first() : FileTransfers::tr("%1 items").arg(names.size());
}

int FileTransfers::download(const QString &uuid, const QList<RemotePick> &picks, const QString &folder)
{
    if (!m_Engine) {
        return 0;
    }
    QStringList names;
    for (const RemotePick &pick : picks) {
        names.append(pick.name);
    }
    int id = m_Engine->download(uuid, picks, folder, titleFor(names));
    m_Unsaved = true;
    tick();
    return id;
}

int FileTransfers::fetch(const QString &uuid, const RemotePick &pick, const QString &folder)
{
    if (!m_Engine) {
        return 0;
    }
    int id = m_Engine->download(uuid, { pick }, folder, pick.name, true);
    tick();
    return id;
}

int FileTransfers::upload(const QString &uuid, const QStringList &paths, const QString &folder)
{
    if (!m_Engine) {
        return 0;
    }
    QStringList names;
    for (const QString &path : paths) {
        names.append(QFileInfo(path).fileName());
    }
    int id = m_Engine->upload(uuid, paths, folder, titleFor(names));
    tick();
    return id;
}

void FileTransfers::setStreaming(bool streaming)
{
    if (m_Engine) {
        m_Engine->setStreaming(streaming);
    }
}

int FileTransfers::find(int id) const
{
    for (int row = 0; row < m_Rows.size(); row++) {
        if (m_Rows[row].view.id == id) {
            return row;
        }
    }
    return -1;
}

void FileTransfers::tick()
{
    if (!m_Engine) {
        return;
    }
    int mine = ++m_Ticks;
    qint64 now = m_Clock.elapsed();
    const QList<BatchView> views = m_Engine->look();
    bool working = false;
    QList<BatchView> hidden;
    QList<BatchView> ended;
    QList<int> alive;
    for (const BatchView &view : views) {
        working = working || !view.over();
        if (view.hidden) {
            hidden.append(view);
            continue;
        }

        alive.append(view.id);
        int at = find(view.id);
        if (at < 0) {
            Row row;
            row.view = view;
            row.seenWire = view.wire;
            row.seenAt = now;
            row.startedAt = now;
            beginInsertRows({}, int(m_Rows.size()), int(m_Rows.size()));
            m_Rows.append(row);
            endInsertRows();
            continue;
        }
        Row &row = m_Rows[at];
        bool wasOver = row.view.over();
        bool started = row.view.state == BatchView::Waiting && view.state == BatchView::Running;
        if (started || (wasOver && !view.over())) {
            row.startedAt = now;
            row.seenAt = now;
            row.seenWire = view.wire;
            row.speed = 0;
        }
        else if (now - row.seenAt >= 200) {
            double fresh = double(view.wire - row.seenWire) * 1000.0 / double(now - row.seenAt);
            double weight = now - row.startedAt < 2000 ? 0.45 : 0.12;
            row.speed += (fresh - row.speed) * weight;
            row.seenAt = now;
            row.seenWire = view.wire;
        }
        row.view = view;
        if (!wasOver && view.over()) {
            ended.append(view);
        }
    }

    for (int row = int(m_Rows.size()) - 1; row >= 0; row--) {
        if (!alive.contains(m_Rows[row].view.id)) {
            beginRemoveRows({}, row, row);
            m_Rows.removeAt(row);
            endRemoveRows();
        }
    }
    if (!m_Rows.isEmpty()) {
        emit dataChanged(index(0), index(int(m_Rows.size()) - 1));
    }
    emit changed();

    for (const BatchView &view : ended) {
        m_Unsaved = true;
        if (view.upload) {
            emit sent(view.uuid, view.place);
        }
    }
    if (m_Unsaved || (working && now - m_SavedAt > SAVE_EVERY_MS)) {
        save();
    }
    for (const BatchView &view : hidden) {
        if (!view.over()) {
            emit fetching(view.id, part(view));
            continue;
        }
        m_Engine->cancel(view.id);
        emit fetched(view.id, view.results.value(0),
                     view.state == BatchView::Finished && view.failed == 0 ? QString() : view.problem);
    }

    if (mine != m_Ticks) {
        return;
    }
    if (!working) {
        m_Timer.stop();
    }
    else if (!m_Timer.isActive()) {
        m_Timer.start();
    }
}

void FileTransfers::save()
{
    m_Unsaved = false;
    m_SavedAt = m_Clock.elapsed();
    FileMemory::setTransfers(m_Engine->record());
}

void FileTransfers::cancel(int id)
{
    if (m_Engine) {
        m_Engine->cancel(id);
        m_Unsaved = true;
        tick();
    }
}

void FileTransfers::retry(int id)
{
    if (m_Engine) {
        m_Engine->retry(id);
        tick();
    }
}

void FileTransfers::dismiss(int id)
{
    cancel(id);
}

void FileTransfers::clearFinished()
{
    QList<int> done;
    for (const Row &row : m_Rows) {
        if (row.view.state == BatchView::Finished) {
            done.append(row.view.id);
        }
    }
    for (int id : done) {
        m_Engine->forget(id);
    }
    m_Unsaved = true;
    tick();
}

void FileTransfers::showInFolder(int id)
{
    int row = find(id);
    if (row >= 0) {
        Files::get()->showInFolder(m_Rows[row].view.results.value(0));
    }
}
