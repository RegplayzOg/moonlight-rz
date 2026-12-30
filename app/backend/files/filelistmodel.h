#pragma once

#include "fileengine.h"
#include "fileitem.h"

#include <QAbstractListModel>
#include <QSet>

class FileListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY shownChanged)
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY shownChanged)
    Q_PROPERTY(int total READ total NOTIFY shownChanged)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged)
    Q_PROPERTY(int selectedFolders READ selectedFolders NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedSize READ selectedSize NOTIFY selectionChanged)
    Q_PROPERTY(int firstSelected READ firstSelected NOTIFY selectionChanged)

public:
    enum Role
    {
        NameRole = Qt::UserRole,
        PathRole,
        FolderRole,
        SizeRole,
        DateRole,
        WordRole,
        IconRole,
        ThumbRole,
        SelectedRole,
        HiddenRole,
        CloudRole,
        WhereRole,
    };

    explicit FileListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setUuid(const QString &uuid);
    void setItems(const QList<FileItem> &items, bool found);
    void setOrder(FileOrder::Order order);
    void setGroup(FileKind::Group group);
    void setShowHidden(bool show);
    void setFilter(const QString &words);

    int hiddenCount() const;
    int total() const;
    int selectedCount() const;
    int selectedFolders() const;
    QString selectedSize() const;
    int firstSelected() const;

    const FileItem *at(int row) const;
    QList<FileItem> selectedItems() const;
    QList<FileItem> shown() const;

    Q_INVOKABLE void pick(int row, bool toggle, bool range);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void invertSelection();
    Q_INVOKABLE bool isSelected(int row) const;
    Q_INVOKABLE int rowOf(const QString &path) const;
    Q_INVOKABLE int findFrom(int row, const QString &start) const;
    Q_INVOKABLE QVariantMap describe(int row) const;

signals:
    void shownChanged();
    void selectionChanged();

private:
    void rebuild();
    bool fits(const FileItem &item) const;
    void tellSelection();

    QString m_Uuid;
    QList<FileItem> m_All;
    QList<int> m_Shown;
    QSet<QString> m_Selected;
    QString m_Anchor;
    QString m_Filter;
    FileOrder::Order m_Order = FileOrder::Name;
    FileKind::Group m_Group = FileKind::Everything;
    bool m_ShowHidden = false;
    bool m_Found = false;
    int m_HiddenCount = 0;
};
