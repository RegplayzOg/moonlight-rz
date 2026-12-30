#include "filebrowser.h"

#include "filecaller.h"
#include "filememory.h"
#include "filepaths.h"
#include "files.h"
#include "filethumbs.h"
#include "filewords.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QUrl>

static constexpr int MOST_KEPT = 12;
static constexpr int MOST_KEPT_ITEMS = 20000;

FileBrowser::FileBrowser(QObject *parent)
    : QObject(parent)
{
    m_Order = qBound(0, FileMemory::value("order", 0).toInt(), 4);
    m_ShowHidden = FileMemory::value("hidden", false).toBool();
    m_Grid = FileMemory::value("grid", false).toBool();
    m_Files.setOrder(FileOrder::Order(m_Order));
    m_Files.setShowHidden(m_ShowHidden);
    m_SearchLater.setSingleShot(true);
    m_SearchLater.setInterval(350);
    connect(&m_SearchLater, &QTimer::timeout, this, &FileBrowser::searchDeep);
    connect(FileLinks::get(), &FileLinks::changed, this, [this](const QString &uuid) {
        if (uuid != m_Uuid) {
            return;
        }
        bool before = m_Link.online;
        m_Link = FileLinks::get()->link(uuid);
        emit linkChanged();
        if (!before && m_Link.online && FileWords::isNetwork(m_Problem)) {
            refresh();
        }
    });
    connect(Files::get()->jobs(), &FileJobs::finished, this, [this](const QString &uuid, const QString &op, int count, const QString &code) {
        if (uuid != m_Uuid) {
            return;
        }
        m_Kept.clear();
        if (!code.isEmpty()) {
            emit failed(FileWords::problemTitle(code), FileWords::problemText(code, pcName()));
        }
        else if (count > 0) {
            emit said(op == QLatin1String("copy") ? tr("Copied") : op == QLatin1String("move") ? tr("Moved")
                      : op == QLatin1String("trash") ? tr("Moved to the Recycle Bin") : tr("Deleted"));
        }
        load({}, true);
    });
    connect(Files::get()->transfers(), &FileTransfers::sent, this, [this](const QString &uuid, const QString &folder) {
        if (uuid == m_Uuid) {
            m_Kept.removeIf([&folder](const Listing &listing) {
                return FilePaths::same(listing.path, folder);
            });
            if (FilePaths::same(folder, m_Path)) {
                load({}, true);
            }
        }
    });
}

void FileBrowser::setUuid(const QString &uuid)
{
    if (uuid == m_Uuid) {
        return;
    }
    m_Uuid = uuid;
    m_Link = FileLinks::get()->link(uuid);
    m_Files.setUuid(uuid);
    emit uuidChanged();
    emit linkChanged();
    emit pinsChanged();
    emit recentsChanged();
    load({}, false);
}

QString FileBrowser::title() const
{
    return atHome() ? pcName() : FilePaths::name(m_Path);
}

QVariantList FileBrowser::crumbs() const
{
    QVariantList all;
    for (const FilePaths::Crumb &crumb : FilePaths::crumbs(m_Path)) {
        all.append(QVariantMap { { "name", crumb.name }, { "path", crumb.path } });
    }
    return all;
}

bool FileBrowser::pinned() const
{
    return !atHome() && FileMemory::isPinned(m_Uuid, m_Path);
}

QString FileBrowser::problemTitle() const
{
    return m_Problem.isEmpty() ? QString() : FileWords::problemTitle(m_Problem);
}

QString FileBrowser::problemText() const
{
    return m_Problem.isEmpty() ? QString() : FileWords::problemText(m_Problem, pcName());
}

QVariantList FileBrowser::pins() const
{
    return FileMemory::pins(m_Uuid);
}

QVariantList FileBrowser::recents() const
{
    return FileMemory::recents(m_Uuid);
}

void FileBrowser::setOrder(int order)
{
    if (order != m_Order) {
        m_Order = order;
        FileMemory::setValue("order", order);
        m_Files.setOrder(FileOrder::Order(order));
        emit lookChanged();
    }
}

void FileBrowser::setGroup(int group)
{
    if (group != m_Group) {
        m_Group = group;
        m_Files.setGroup(FileKind::Group(group));
        emit lookChanged();
    }
}

void FileBrowser::setShowHidden(bool show)
{
    if (show != m_ShowHidden) {
        m_ShowHidden = show;
        FileMemory::setValue("hidden", show);
        m_Files.setShowHidden(show);
        emit lookChanged();
    }
}

void FileBrowser::setGrid(bool grid)
{
    if (grid != m_Grid) {
        m_Grid = grid;
        FileMemory::setValue("grid", grid);
        emit lookChanged();
    }
}

void FileBrowser::setBusy(bool busy, bool searching)
{
    if (busy != m_Busy || searching != m_Searching) {
        m_Busy = busy;
        m_Searching = searching;
    }
    emit busyChanged();
}

void FileBrowser::setProblem(const QString &problem)
{
    if (problem != m_Problem) {
        m_Problem = problem;
        emit problemChanged();
    }
}

void FileBrowser::go(const QString &path)
{
    if (FilePaths::same(path, m_Path) && m_Query.isEmpty() && path.isEmpty() == m_Path.isEmpty()) {
        refresh();
        return;
    }
    QString mark;
    if (!m_Path.isEmpty() && FilePaths::inside(m_Path, path)) {
        QString child = m_Path;
        while (!child.isEmpty() && !FilePaths::same(FilePaths::parent(child), path)) {
            child = FilePaths::parent(child);
        }
        mark = child;
    }
    const FileItem *first = m_Files.at(m_Files.firstSelected());
    m_Back.append({ m_Path, first ? first->path() : QString() });
    if (m_Back.size() > 100) {
        m_Back.removeFirst();
    }
    m_Forward.clear();
    move(path, mark);
}

void FileBrowser::back()
{
    if (m_Back.isEmpty()) {
        return;
    }
    Stop stop = m_Back.takeLast();
    m_Forward.append({ m_Path, {} });
    QString mark = stop.mark;
    if (mark.isEmpty() && !m_Path.isEmpty() && FilePaths::same(FilePaths::parent(m_Path), stop.path)) {
        mark = m_Path;
    }
    move(stop.path, mark);
}

void FileBrowser::forward()
{
    if (m_Forward.isEmpty()) {
        return;
    }
    Stop stop = m_Forward.takeLast();
    m_Back.append({ m_Path, {} });
    move(stop.path, stop.mark);
}

void FileBrowser::up()
{
    if (!atHome()) {
        go(FilePaths::parent(m_Path));
    }
}

void FileBrowser::move(const QString &path, const QString &mark)
{
    m_Path = path;
    m_Files.clearSelection();
    if (!m_Query.isEmpty()) {
        m_Query.clear();
        m_SearchLater.stop();
        m_Files.setFilter({});
        emit queryChanged();
    }
    m_More = false;
    setProblem({});
    emit placeChanged();
    emit pinsChanged();
    load(mark, false);
}

void FileBrowser::keep(const Listing &listing)
{
    m_Kept.removeIf([&listing](const Listing &old) {
        return FilePaths::same(old.path, listing.path);
    });
    m_Kept.append(listing);
    qsizetype items = 0;
    for (const Listing &one : m_Kept) {
        items += one.items.size();
    }
    while (m_Kept.size() > 1 && (m_Kept.size() > MOST_KEPT || items > MOST_KEPT_ITEMS)) {
        items -= m_Kept.first().items.size();
        m_Kept.removeFirst();
    }
}

static bool sameItems(const QList<FileItem> &a, const QList<FileItem> &b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (qsizetype i = 0; i < a.size(); i++) {
        if (a[i].name != b[i].name || a[i].size != b[i].size || a[i].modified != b[i].modified
                || a[i].hidden != b[i].hidden || a[i].cloud != b[i].cloud) {
            return false;
        }
    }
    return true;
}

void FileBrowser::load(const QString &mark, bool quiet)
{
    if (m_Loading) {
        m_Loading->cancel();
        m_Loading.reset();
    }
    if (!m_KnowPlaces || atHome()) {
        loadPlaces();
    }
    if (!m_Query.isEmpty()) {
        searchDeep();
        return;
    }
    if (atHome()) {
        m_Files.setItems({}, false);
        setBusy(!m_KnowPlaces, false);
        emit arrived({});
        return;
    }

    bool shown = quiet && !m_Files.shown().isEmpty();
    auto before = std::make_shared<Listing>();
    for (const Listing &listing : m_Kept) {
        if (FilePaths::same(listing.path, m_Path)) {
            *before = listing;
            m_Files.setItems(listing.items, false);
            m_More = listing.more;
            shown = true;
            emit arrived(mark);
        }
    }
    if (!shown) {
        m_Files.setItems({}, false);
    }
    setBusy(!shown, false);

    QString path = m_Path;
    PcLink link = m_Link;
    auto result = std::make_shared<FileCallResult>();
    auto listing = std::make_shared<Listing>();
    m_Loading = FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        *result = fileCall(wire, link, token, "GET", "list", WireQuery().add("path", path));
        if (result->ok()) {
            QJsonObject told = result->json();
            QString folder = told.value("path").toString(path);
            const QJsonArray items = told.value("items").toArray();
            listing->path = path;
            listing->more = told.value("more").toBool();
            listing->items.reserve(items.size());
            for (const QJsonValue &item : items) {
                listing->items.append(FileItem::read(item.toObject(), folder));
            }
        }
    }, [=]() {
        m_Loading.reset();
        setProblem(result->problem);
        if (!result->ok()) {
            m_Files.setItems({}, false);
            setBusy(false, false);
            return;
        }
        m_More = listing->more;
        bool same = shown && !before->path.isEmpty() && sameItems(before->items, listing->items);
        if (!same) {
            QString keepMark = mark;
            if (keepMark.isEmpty()) {
                const FileItem *first = m_Files.at(m_Files.firstSelected());
                keepMark = first ? first->path() : QString();
            }
            m_Files.setItems(listing->items, false);
            setBusy(false, false);
            if (!shown || !keepMark.isEmpty()) {
                emit arrived(keepMark);
            }
        }
        else {
            setBusy(false, false);
        }
        keep(*listing);
    });
}

void FileBrowser::loadPlaces()
{
    if (m_LoadingPlaces) {
        return;
    }
    PcLink link = m_Link;
    auto result = std::make_shared<FileCallResult>();
    m_LoadingPlaces = FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        *result = fileCall(wire, link, token, "GET", "places", {});
    }, [this, result]() {
        m_LoadingPlaces.reset();
        if (!result->ok()) {
            if (atHome()) {
                m_KnowPlaces = false;
                m_Places.clear();
                m_Drives.clear();
                setProblem(result->problem);
                setBusy(false, false);
                emit placesChanged();
            }
            return;
        }
        if (atHome()) {
            setProblem({});
        }
        QJsonObject told = result->json();
        static const QHash<QString, const char *> names = {
            { "home", QT_TR_NOOP("My folder") },
            { "desktop", QT_TR_NOOP("Desktop") },
            { "downloads", QT_TR_NOOP("Downloads") },
            { "documents", QT_TR_NOOP("Documents") },
            { "pictures", QT_TR_NOOP("Pictures") },
            { "videos", QT_TR_NOOP("Videos") },
            { "music", QT_TR_NOOP("Music") },
            { "onedrive", QT_TR_NOOP("OneDrive") },
        };
        m_Places.clear();
        const QJsonArray places = told.value("places").toArray();
        for (const QJsonValue &value : places) {
            QString kind = value.toObject().value("kind").toString();
            QString path = value.toObject().value("path").toString();
            if (kind == QLatin1String("home")) {
                m_Home = path;
            }
            if (!path.isEmpty()) {
                m_Places.append(QVariantMap {
                    { "kind", kind },
                    { "path", path },
                    { "name", names.contains(kind) ? tr(names.value(kind)) : FilePaths::name(path) },
                });
            }
        }
        m_Drives.clear();
        const QJsonArray drives = told.value("drives").toArray();
        for (const QJsonValue &value : drives) {
            QJsonObject drive = value.toObject();
            QString path = drive.value("path").toString();
            QString type = drive.value("type").toString();
            QString label = drive.value("label").toString();
            if (label.isEmpty()) {
                label = type == QLatin1String("removable") ? tr("USB drive") : type == QLatin1String("network") ? tr("Network drive")
                      : type == QLatin1String("disc") ? tr("Disc") : tr("Local disk");
            }
            qint64 total = drive.value("total").toInteger();
            qint64 free = drive.value("free").toInteger();
            m_Drives.append(QVariantMap {
                { "path", path },
                { "type", type },
                { "name", QStringLiteral("%1 (%2)").arg(label, path.left(2)) },
                { "space", total > 0 ? (free * 20 < total ? tr("Almost full, %1 free of %2") : tr("%1 free of %2")).arg(FileWords::size(free), FileWords::size(total)) : QString() },
                { "used", total > 0 ? 1.0 - double(free) / double(total) : 0.0 },
            });
        }
        m_CanWrite = told.value("write").toBool();
        m_CanOpen = told.value("open").toBool();
        m_KnowPlaces = true;
        emit placesChanged();
        if (atHome() && m_Query.isEmpty()) {
            setBusy(false, false);
        }
    });
}

void FileBrowser::refresh()
{
    m_Link = FileLinks::get()->link(m_Uuid);
    m_Kept.removeIf([this](const Listing &listing) {
        return FilePaths::same(listing.path, m_Path);
    });
    setProblem({});
    load({}, true);
}

void FileBrowser::search(const QString &words)
{
    QString clean = words.trimmed();
    if (clean == m_Query) {
        return;
    }
    bool started = m_Query.isEmpty();
    m_Query = clean;
    emit queryChanged();
    m_Files.clearSelection();
    if (clean.isEmpty()) {
        m_SearchLater.stop();
        m_Files.setFilter({});
        load({}, false);
        return;
    }
    if (started && m_Loading) {
        m_Loading->cancel();
        m_Loading.reset();
    }
    m_Files.setFilter(clean);
    setBusy(true, true);
    m_SearchLater.start();
}

void FileBrowser::searchDeep()
{
    QString from = atHome() ? m_Home : m_Path;
    if (m_Loading) {
        m_Loading->cancel();
        m_Loading.reset();
    }
    if (from.isEmpty()) {
        setBusy(false, false);
        return;
    }
    setBusy(true, true);
    PcLink link = m_Link;
    QString words = m_Query;
    auto result = std::make_shared<FileCallResult>();
    auto items = std::make_shared<QList<FileItem>>();
    auto more = std::make_shared<bool>(false);
    m_Loading = FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        *result = fileCall(wire, link, token, "GET", "search", WireQuery().add("path", from).add("q", words));
        if (result->ok()) {
            QJsonObject told = result->json();
            *more = told.value("more").toBool();
            const QJsonArray found = told.value("items").toArray();
            for (const QJsonValue &item : found) {
                items->append(FileItem::read(item.toObject(), from));
            }
        }
    }, [=]() {
        m_Loading.reset();
        setProblem(result->problem);
        if (result->ok()) {
            m_More = *more;
            m_Files.setItems(*items, true);
        }
        setBusy(false, false);
        emit arrived({});
    });
}

void FileBrowser::setPinned(const QString &path, bool pinned)
{
    FileMemory::setPinned(m_Uuid, path, pinned);
    emit pinsChanged();
    emit said(pinned ? tr("Pinned to the start page") : tr("No longer pinned"));
}

void FileBrowser::dropRecent(const QString &path)
{
    FileMemory::dropRecent(m_Uuid, path);
    emit recentsChanged();
}

void FileBrowser::clearRecents()
{
    FileMemory::clearRecents(m_Uuid);
    emit recentsChanged();
}

void FileBrowser::addRecent(const QVariantMap &item)
{
    FileMemory::addRecent(m_Uuid, item.value("path").toString(), item.value("size").toLongLong(), item.value("modified").toLongLong());
    emit recentsChanged();
}

QStringList FileBrowser::selectedPaths() const
{
    QStringList paths;
    for (const FileItem &item : m_Files.selectedItems()) {
        paths.append(item.path());
    }
    return paths;
}

static QString localFolder(const QString &folder)
{
    if (!folder.isEmpty()) {
        QUrl url(folder);
        return url.isLocalFile() ? url.toLocalFile() : folder;
    }
    return Files::get()->downloadFolder();
}

int FileBrowser::download(const QString &folder)
{
    QList<RemotePick> picks;
    const QList<FileItem> items = m_Files.selectedItems();
    for (const FileItem &item : items) {
        picks.append({ item.path(), item.name, item.isFolder, item.size, item.modified });
    }
    if (picks.isEmpty()) {
        return 0;
    }
    return Files::get()->transfers()->download(m_Uuid, picks, localFolder(folder));
}

int FileBrowser::downloadOne(const QVariantMap &item, const QString &folder)
{
    RemotePick pick;
    pick.path = item.value("path").toString();
    pick.name = FilePaths::name(pick.path);
    pick.isFolder = item.value("isFolder").toBool();
    pick.size = item.value("size").toLongLong();
    pick.modified = item.value("modified").toLongLong();
    return Files::get()->transfers()->download(m_Uuid, { pick }, localFolder(folder));
}

int FileBrowser::send(const QVariantList &urls, const QString &folder)
{
    QStringList paths;
    for (const QVariant &value : urls) {
        QUrl url = value.toUrl();
        QString path = url.isLocalFile() ? url.toLocalFile() : QString();
        QFileInfo info(path);
        if (!path.isEmpty() && info.exists() && info.isReadable()) {
            paths.append(path);
        }
    }
    if (paths.isEmpty()) {
        return 0;
    }
    return Files::get()->transfers()->upload(m_Uuid, paths, folder.isEmpty() ? m_Path : folder);
}

void FileBrowser::act(const char *route, const WireQuery &query, std::function<void(const QJsonObject &)> then)
{
    PcLink link = m_Link;
    auto result = std::make_shared<FileCallResult>();
    FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        *result = fileCall(wire, link, token, "POST", route, query);
    }, [this, result, then]() {
        if (!result->ok()) {
            emit failed(FileWords::problemTitle(result->problem), FileWords::problemText(result->problem, pcName()));
            return;
        }
        then(result->json());
    });
}

void FileBrowser::newFolder(const QString &name)
{
    act("folder", WireQuery().add("path", m_Path).add("name", name), [this](const QJsonObject &told) {
        m_Kept.clear();
        load(told.value("path").toString(), true);
    });
}

void FileBrowser::rename(const QString &path, const QString &name)
{
    act("rename", WireQuery().add("path", path).add("name", name), [this](const QJsonObject &told) {
        m_Kept.clear();
        m_Files.clearSelection();
        load(told.value("path").toString(), true);
    });
}

void FileBrowser::openOnPc(const QString &path)
{
    act("open", WireQuery().add("path", path), [this](const QJsonObject &) {
        emit said(tr("Opened on %1").arg(pcName()));
    });
}

QString FileBrowser::nameProblem(const QString &name) const
{
    return FileWords::nameProblem(FilePaths::nameProblem(name));
}

QString FileBrowser::freeFolderName() const
{
    QString base = tr("New folder");
    QString option = base;
    for (int number = 2; m_Files.rowOf(FilePaths::join(m_Path, option)) >= 0; number++) {
        option = QStringLiteral("%1 (%2)").arg(base).arg(number);
    }
    return option;
}

QVariantList FileBrowser::neighbours(const QString &path, int way) const
{
    QVariantList all;
    QString folder = FilePaths::parent(path);
    for (int row = 0; row < m_Files.rowCount(); row++) {
        const FileItem *item = m_Files.at(row);
        if (item->isFolder || int(FileKind::way(item->name, false)) != way || !FilePaths::same(item->folder, folder)) {
            continue;
        }
        all.append(m_Files.describe(row));
    }
    return all;
}
