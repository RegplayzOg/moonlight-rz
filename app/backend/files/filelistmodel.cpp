#include "filelistmodel.h"

#include "filepaths.h"
#include "filethumbs.h"
#include "filewords.h"

FileListModel::FileListModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int FileListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_Shown.size());
}

const FileItem *FileListModel::at(int row) const
{
    return row >= 0 && row < m_Shown.size() ? &m_All[m_Shown[row]] : nullptr;
}

QVariant FileListModel::data(const QModelIndex &index, int role) const
{
    const FileItem *item = at(index.row());
    if (!item) {
        return {};
    }
    switch (role) {
    case NameRole:
    case Qt::DisplayRole:
        return item->name;
    case PathRole:
        return item->path();
    case FolderRole:
        return item->isFolder;
    case SizeRole:
        return item->isFolder ? QString() : FileWords::size(item->size);
    case DateRole:
        return FileWords::date(item->modified);
    case WordRole:
        return FileKind::word(item->name, item->isFolder);
    case IconRole:
        return FileKind::icon(item->kind);
    case ThumbRole:
        if (!item->cloud && FileKind::hasThumb(item->name, item->kind)) {
            FilePictureId id { m_Uuid, item->path(), item->size, item->modified };
            return QString(QStringLiteral("image://filethumbs/") + id.text());
        }
        return QString();
    case SelectedRole:
        return m_Selected.contains(item->path());
    case HiddenRole:
        return item->hidden;
    case CloudRole:
        return item->cloud;
    case WhereRole:
        return m_Found ? item->folder : QString();
    default:
        return {};
    }
}

QHash<int, QByteArray> FileListModel::roleNames() const
{
    return {
        { NameRole, "name" },
        { PathRole, "path" },
        { FolderRole, "isFolder" },
        { SizeRole, "sizeText" },
        { DateRole, "dateText" },
        { WordRole, "word" },
        { IconRole, "icon" },
        { ThumbRole, "thumb" },
        { SelectedRole, "selected" },
        { HiddenRole, "faint" },
        { CloudRole, "cloud" },
        { WhereRole, "where" },
    };
}

void FileListModel::setUuid(const QString &uuid)
{
    m_Uuid = uuid;
}

void FileListModel::setItems(const QList<FileItem> &items, bool found)
{
    m_All = items;
    m_Found = found;
    rebuild();
}

void FileListModel::setOrder(FileOrder::Order order)
{
    if (m_Order != order) {
        m_Order = order;
        rebuild();
    }
}

void FileListModel::setGroup(FileKind::Group group)
{
    if (m_Group != group) {
        m_Group = group;
        rebuild();
    }
}

void FileListModel::setShowHidden(bool show)
{
    if (m_ShowHidden != show) {
        m_ShowHidden = show;
        rebuild();
    }
}

void FileListModel::setFilter(const QString &words)
{
    if (m_Filter != words) {
        m_Filter = words;
        rebuild();
    }
}

bool FileListModel::fits(const FileItem &item) const
{
    if (m_Group != FileKind::Everything && !(item.isFolder && m_Filter.isEmpty() && !m_Found)
            && !FileKind::belongs(item.kind, m_Group)) {
        return false;
    }
    return m_Filter.isEmpty() || item.name.contains(m_Filter, Qt::CaseInsensitive);
}

void FileListModel::rebuild()
{
    beginResetModel();
    FileOrder::sort(m_All, m_Order);
    m_Shown.clear();
    m_HiddenCount = 0;
    QSet<QString> still;
    for (int i = 0; i < m_All.size(); i++) {
        const FileItem &item = m_All[i];
        if (!fits(item)) {
            continue;
        }
        if (item.hidden && !m_ShowHidden) {
            m_HiddenCount++;
            continue;
        }
        m_Shown.append(i);
        if (!m_Selected.isEmpty()) {
            QString path = item.path();
            if (m_Selected.contains(path)) {
                still.insert(path);
            }
        }
    }
    bool changed = still.size() != m_Selected.size();
    m_Selected = still;
    endResetModel();
    emit shownChanged();
    if (changed) {
        emit selectionChanged();
    }
}

int FileListModel::hiddenCount() const
{
    return m_HiddenCount;
}

int FileListModel::total() const
{
    return int(m_All.size());
}

int FileListModel::selectedCount() const
{
    return int(m_Selected.size());
}

int FileListModel::selectedFolders() const
{
    int folders = 0;
    for (const FileItem &item : selectedItems()) {
        folders += item.isFolder;
    }
    return folders;
}

QString FileListModel::selectedSize() const
{
    qint64 bytes = 0;
    bool files = false;
    for (const FileItem &item : selectedItems()) {
        bytes += item.size;
        files = files || !item.isFolder;
    }
    return files ? FileWords::size(bytes) : QString();
}

int FileListModel::firstSelected() const
{
    if (m_Selected.isEmpty()) {
        return -1;
    }
    for (int row = 0; row < m_Shown.size(); row++) {
        if (m_Selected.contains(at(row)->path())) {
            return row;
        }
    }
    return -1;
}

QList<FileItem> FileListModel::selectedItems() const
{
    QList<FileItem> items;
    if (m_Selected.isEmpty()) {
        return items;
    }
    for (int index : m_Shown) {
        if (m_Selected.contains(m_All[index].path())) {
            items.append(m_All[index]);
        }
    }
    return items;
}

QList<FileItem> FileListModel::shown() const
{
    QList<FileItem> items;
    for (int index : m_Shown) {
        items.append(m_All[index]);
    }
    return items;
}

void FileListModel::tellSelection()
{
    if (!m_Shown.isEmpty()) {
        emit dataChanged(index(0), index(int(m_Shown.size()) - 1), { SelectedRole });
    }
    emit selectionChanged();
}

void FileListModel::pick(int row, bool toggle, bool range)
{
    const FileItem *item = at(row);
    if (!item) {
        return;
    }
    QString path = item->path();
    if (range) {
        int from = m_Anchor.isEmpty() ? row : rowOf(m_Anchor);
        if (from < 0) {
            from = row;
        }
        if (!toggle) {
            m_Selected.clear();
        }
        for (int i = qMin(from, row); i <= qMax(from, row); i++) {
            m_Selected.insert(at(i)->path());
        }
        if (m_Anchor.isEmpty()) {
            m_Anchor = path;
        }
    }
    else if (toggle) {
        if (!m_Selected.remove(path)) {
            m_Selected.insert(path);
        }
        m_Anchor = path;
    }
    else {
        if (m_Selected.size() == 1 && m_Selected.contains(path)) {
            m_Anchor = path;
            return;
        }
        m_Selected = { path };
        m_Anchor = path;
    }
    tellSelection();
}

void FileListModel::selectAll()
{
    for (int row = 0; row < m_Shown.size(); row++) {
        m_Selected.insert(at(row)->path());
    }
    tellSelection();
}

void FileListModel::clearSelection()
{
    if (!m_Selected.isEmpty()) {
        m_Selected.clear();
        tellSelection();
    }
}

void FileListModel::invertSelection()
{
    QSet<QString> other;
    for (int row = 0; row < m_Shown.size(); row++) {
        QString path = at(row)->path();
        if (!m_Selected.contains(path)) {
            other.insert(path);
        }
    }
    m_Selected = other;
    tellSelection();
}

bool FileListModel::isSelected(int row) const
{
    const FileItem *item = at(row);
    return item && m_Selected.contains(item->path());
}

int FileListModel::rowOf(const QString &path) const
{
    for (int row = 0; row < m_Shown.size(); row++) {
        const FileItem &item = m_All[m_Shown[row]];
        if (path.endsWith(item.name, Qt::CaseInsensitive) && FilePaths::same(item.path(), path)) {
            return row;
        }
    }
    return -1;
}

int FileListModel::findFrom(int row, const QString &start) const
{
    int count = int(m_Shown.size());
    for (int i = 0; i < count; i++) {
        int at = (qMax(0, row) + i) % count;
        if (m_All[m_Shown[at]].name.startsWith(start, Qt::CaseInsensitive)) {
            return at;
        }
    }
    return -1;
}

QVariantMap FileListModel::describe(int row) const
{
    const FileItem *item = at(row);
    if (!item) {
        return {};
    }
    QModelIndex spot = index(row);
    QVariantMap told;
    const QHash<int, QByteArray> names = roleNames();
    for (auto role = names.constBegin(); role != names.constEnd(); ++role) {
        told.insert(QString::fromLatin1(role.value()), data(spot, role.key()));
    }
    told.insert(QStringLiteral("size"), double(item->size));
    told.insert(QStringLiteral("modified"), double(item->modified));
    told.insert(QStringLiteral("folder"), item->folder);
    told.insert(QStringLiteral("way"), int(FileKind::way(item->name, item->isFolder)));
    told.insert(QStringLiteral("starts"), FileKind::neverStart(item->name));
    return told;
}
