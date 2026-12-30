#pragma once

#include "filelistmodel.h"

#include <QHash>
#include <QObject>
#include <QTimer>
#include <QVariant>

class FileBrowser : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString uuid READ uuid WRITE setUuid NOTIFY uuidChanged)
    Q_PROPERTY(QString pcName READ pcName NOTIFY linkChanged)
    Q_PROPERTY(bool online READ online NOTIFY linkChanged)
    Q_PROPERTY(QString path READ path NOTIFY placeChanged)
    Q_PROPERTY(QString title READ title NOTIFY placeChanged)
    Q_PROPERTY(QVariantList crumbs READ crumbs NOTIFY placeChanged)
    Q_PROPERTY(bool atHome READ atHome NOTIFY placeChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY placeChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY placeChanged)
    Q_PROPERTY(bool pinned READ pinned NOTIFY pinsChanged)
    Q_PROPERTY(QString query READ query NOTIFY queryChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY busyChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool more READ more NOTIFY busyChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged)
    Q_PROPERTY(QString problemTitle READ problemTitle NOTIFY problemChanged)
    Q_PROPERTY(QString problemText READ problemText NOTIFY problemChanged)
    Q_PROPERTY(bool canWrite READ canWrite NOTIFY placesChanged)
    Q_PROPERTY(bool canOpen READ canOpen NOTIFY placesChanged)
    Q_PROPERTY(QVariantList places READ places NOTIFY placesChanged)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY placesChanged)
    Q_PROPERTY(QVariantList pins READ pins NOTIFY pinsChanged)
    Q_PROPERTY(QVariantList recents READ recents NOTIFY recentsChanged)
    Q_PROPERTY(FileListModel *files READ files CONSTANT)
    Q_PROPERTY(int order READ order WRITE setOrder NOTIFY lookChanged)
    Q_PROPERTY(int group READ group WRITE setGroup NOTIFY lookChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY lookChanged)
    Q_PROPERTY(bool grid READ grid WRITE setGrid NOTIFY lookChanged)

public:
    explicit FileBrowser(QObject *parent = nullptr);

    QString uuid() const { return m_Uuid; }
    void setUuid(const QString &uuid);
    QString pcName() const { return m_Link.name; }
    bool online() const { return m_Link.online; }
    QString path() const { return m_Path; }
    QString title() const;
    QVariantList crumbs() const;
    bool atHome() const { return m_Path.isEmpty(); }
    bool canGoBack() const { return !m_Back.isEmpty(); }
    bool canGoForward() const { return !m_Forward.isEmpty(); }
    bool pinned() const;
    QString query() const { return m_Query; }
    bool searching() const { return m_Searching; }
    bool busy() const { return m_Busy; }
    bool more() const { return m_More; }
    QString problem() const { return m_Problem; }
    QString problemTitle() const;
    QString problemText() const;
    bool canWrite() const { return m_CanWrite; }
    bool canOpen() const { return m_CanOpen; }
    QVariantList places() const { return m_Places; }
    QVariantList drives() const { return m_Drives; }
    QVariantList pins() const;
    QVariantList recents() const;
    FileListModel *files() { return &m_Files; }
    int order() const { return m_Order; }
    void setOrder(int order);
    int group() const { return m_Group; }
    void setGroup(int group);
    bool showHidden() const { return m_ShowHidden; }
    void setShowHidden(bool show);
    bool grid() const { return m_Grid; }
    void setGrid(bool grid);

    Q_INVOKABLE void go(const QString &path);
    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void search(const QString &words);
    Q_INVOKABLE void setPinned(const QString &path, bool pinned);
    Q_INVOKABLE void dropRecent(const QString &path);
    Q_INVOKABLE void clearRecents();
    Q_INVOKABLE QStringList selectedPaths() const;
    Q_INVOKABLE int download(const QString &folder);
    Q_INVOKABLE int downloadOne(const QVariantMap &item, const QString &folder);
    Q_INVOKABLE int send(const QVariantList &urls, const QString &folder);
    Q_INVOKABLE void newFolder(const QString &name);
    Q_INVOKABLE void rename(const QString &path, const QString &name);
    Q_INVOKABLE void openOnPc(const QString &path);
    Q_INVOKABLE QString nameProblem(const QString &name) const;
    Q_INVOKABLE QString freeFolderName() const;
    Q_INVOKABLE void addRecent(const QVariantMap &item);
    Q_INVOKABLE QVariantList neighbours(const QString &path, int way) const;

signals:
    void uuidChanged();
    void linkChanged();
    void placeChanged();
    void queryChanged();
    void busyChanged();
    void problemChanged();
    void placesChanged();
    void pinsChanged();
    void recentsChanged();
    void lookChanged();
    void arrived(const QString &highlight);
    void failed(const QString &title, const QString &text);
    void said(const QString &text);

private:
    struct Stop
    {
        QString path;
        QString mark;
    };

    struct Listing
    {
        QString path;
        QList<FileItem> items;
        bool more = false;
    };

    void move(const QString &path, const QString &mark);
    void load(const QString &mark, bool quiet);
    void loadPlaces();
    void searchDeep();
    void setBusy(bool busy, bool searching);
    void setProblem(const QString &problem);
    void keep(const Listing &listing);
    void act(const char *route, const WireQuery &query, std::function<void(const QJsonObject &)> then);

    QString m_Uuid;
    PcLink m_Link;
    QString m_Path;
    QString m_Query;
    QList<Stop> m_Back;
    QList<Stop> m_Forward;
    QList<Listing> m_Kept;
    QString m_Problem;
    bool m_Busy = false;
    bool m_Searching = false;
    bool m_More = false;
    bool m_CanWrite = false;
    bool m_CanOpen = false;
    bool m_KnowPlaces = false;
    QVariantList m_Places;
    QVariantList m_Drives;
    QString m_Home;
    FileListModel m_Files;
    int m_Order;
    int m_Group = 0;
    bool m_ShowHidden;
    bool m_Grid;
    FileTokenPtr m_Loading;
    FileTokenPtr m_LoadingPlaces;
    QTimer m_SearchLater;
};
