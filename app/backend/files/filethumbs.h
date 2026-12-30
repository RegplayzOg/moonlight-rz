#pragma once

#include "filecrew.h"

#include <QCache>
#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QSet>

#include <memory>

struct FilePictureId
{
    QString uuid;
    QString path;
    qint64 size = 0;
    qint64 modified = 0;

    QString text() const;
    static FilePictureId read(const QString &text);
};

class FileThumbs
{
public:
    static constexpr int LANES = 3;
    static constexpr int MOST_MEMORY = 24 * 1024 * 1024;

    static FileThumbs *get();

    struct Wish
    {
        FilePictureId id;
        int side = 128;
        FileTokenPtr token;
        std::function<void(const QImage &)> done;
    };

    bool find(const FilePictureId &id, int side, QImage *image);
    void ask(const Wish &wish);
    void halt();

    static QImage rounded(const QImage &image);
    static QImage fetch(FileWire &wire, const FilePictureId &id, int side, const FileTokenPtr &token, QString *problem);

private:
    FileThumbs();
    int step(FileWire &wire);
    static QString key(const FilePictureId &id, int side);

    QMutex m_Mutex;
    QCache<QString, QImage> m_Kept;
    QSet<QString> m_Without;
    QList<Wish> m_Wishes;
    std::unique_ptr<FileCrew> m_Crew;
};

class FileThumbProvider : public QQuickAsyncImageProvider
{
    Q_OBJECT

public:
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &wanted) override;
};

class FilePictureProvider : public QQuickAsyncImageProvider
{
    Q_OBJECT

public:
    static constexpr int LONGEST = 4096;

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &wanted) override;
    static QImage decode(const QByteArray &data);
};
