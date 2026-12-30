#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

class FileKind
{
public:
    enum Kind
    {
        Folder,
        Picture,
        Video,
        Sound,
        Pdf,
        Document,
        Sheet,
        Slides,
        Text,
        Archive,
        Program,
        Other,
    };

    enum Group
    {
        Everything,
        Videos,
        Pictures,
        Music,
        Documents,
    };

    enum Way
    {
        OpenFolder,
        PlayVideo,
        PlayMusic,
        ShowPicture,
        ShowText,
        OpenOutside,
        NeverStart,
    };

    static Kind of(const QString &name);
    static bool belongs(Kind kind, Group group);
    static bool hasThumb(const QString &name, Kind kind);
    static bool neverStart(const QString &name);
    static bool looksLikeText(const QString &name);
    static Way way(const QString &name, bool folder);
    static QString word(const QString &name, bool folder);
    static QString icon(Kind kind);
};

struct FileItem
{
    QString name;
    QString folder;
    QString key;
    qint64 size = 0;
    qint64 modified = 0;
    bool isFolder = false;
    bool hidden = false;
    bool link = false;
    bool cloud = false;
    FileKind::Kind kind = FileKind::Other;

    QString path() const;
    static FileItem read(const QJsonObject &from, const QString &folder);
    static QString naturalKey(const QString &name);
};

class FileOrder
{
public:
    enum Order
    {
        Name,
        Newest,
        Oldest,
        Largest,
        Type,
    };

    static void sort(QList<FileItem> &items, Order order);
};
