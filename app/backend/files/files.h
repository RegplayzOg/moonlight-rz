#pragma once

#include "filejobs.h"
#include "fileopener.h"
#include "fileplayer.h"
#include "filetransfers.h"

#include <QFont>
#include <QObject>
#include <QUrl>

class QQmlEngine;

class Files : public QObject
{
    Q_OBJECT
    Q_PROPERTY(FileTransfers *transfers READ transfers CONSTANT)
    Q_PROPERTY(FileJobs *jobs READ jobs CONSTANT)
    Q_PROPERTY(FileOpener *opener READ opener CONSTANT)
    Q_PROPERTY(FilePlayer *player READ player CONSTANT)
    Q_PROPERTY(QString downloadFolderName READ downloadFolderName NOTIFY downloadFolderChanged)

public:
    static Files *get();
    static bool started();
    static void registerTypes();
    static void addPictures(QQmlEngine *engine);
    static int check(const QString &clip);

    FileTransfers *transfers() { return m_Transfers; }
    FileJobs *jobs() { return m_Jobs; }
    FileOpener *opener() { return m_Opener; }
    FilePlayer *player() { return m_Player; }

    QString downloadFolder() const;
    QString downloadFolderName() const;
    void showInFolder(const QString &path) const;
    void setStreaming(bool streaming);
    void halt();

    Q_INVOKABLE void setDownloadFolder(const QUrl &folder);
    Q_INVOKABLE QFont numbers(const QFont &base, int size) const;
    Q_INVOKABLE QString clock(double milliseconds, bool hours) const;
    Q_INVOKABLE QString problemTitle(const QString &code) const;
    Q_INVOKABLE QString problemText(const QString &code, const QString &pcName) const;
    Q_INVOKABLE bool canRetry(const QString &code) const;
    Q_INVOKABLE int way(const QString &path) const;
    Q_INVOKABLE bool neverStarts(const QString &path) const;
    Q_INVOKABLE QString pictureUrl(const QString &uuid, const QVariantMap &item) const;
    Q_INVOKABLE QString thumbUrl(const QString &uuid, const QVariantMap &item) const;
    Q_INVOKABLE bool moves(const QString &path) const;
    Q_INVOKABLE void copyText(const QString &text) const;
    Q_INVOKABLE QVariant setting(const QString &name, const QVariant &otherwise) const;
    Q_INVOKABLE void setSetting(const QString &name, const QVariant &value) const;

signals:
    void streamStarting();
    void downloadFolderChanged();

private:
    explicit Files(QObject *parent);

    FileTransfers *m_Transfers;
    FileJobs *m_Jobs;
    FileOpener *m_Opener;
    FilePlayer *m_Player;
    bool m_Halted = false;
};
