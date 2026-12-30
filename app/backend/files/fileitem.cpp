#include "fileitem.h"

#include "filepaths.h"

#include <QCoreApplication>
#include <QHash>
#include <QSet>

#include <algorithm>

static const QHash<QString, FileKind::Kind> &kinds()
{
    static const QHash<QString, FileKind::Kind> table = [] {
        QHash<QString, FileKind::Kind> all;
        auto add = [&all](FileKind::Kind kind, const char *words) {
            for (const QString &word : QString::fromLatin1(words).split(' ')) {
                all.insert(word, kind);
            }
        };
        add(FileKind::Picture, "jpg jpeg jpe jfif png gif webp bmp heic heif avif tif tiff ico svg psd raw cr2 nef arw dng");
        add(FileKind::Video, "mp4 m4v mkv webm mov avi wmv flv mpg mpeg ts m2ts mts 3gp ogv vob");
        add(FileKind::Sound, "mp3 m4a m4b aac wav flac ogg oga opus wma mid midi aiff aif");
        add(FileKind::Pdf, "pdf");
        add(FileKind::Document, "doc docx odt rtf epub pages");
        add(FileKind::Sheet, "xls xlsx ods csv numbers");
        add(FileKind::Slides, "ppt pptx odp key");
        add(FileKind::Text, "txt log md ini cfg conf json jsonc xml yml yaml toml properties html htm css js jsx ts tsx java kt py lua luau rs go c h cpp hpp cs php rb sh bat cmd ps1 vbs sql gradle env gitignore srt vtt reg inf nfo");
        add(FileKind::Archive, "zip rar 7z tar gz bz2 xz zst cab iso img mrpack");
        add(FileKind::Program, "exe msi msix appx lnk url apk dll sys jar scr com desktop appimage run");
        all.insert(QStringLiteral("ts"), FileKind::Video);
        return all;
    }();
    return table;
}

FileKind::Kind FileKind::of(const QString &name)
{
    return kinds().value(FilePaths::extension(name), Other);
}

bool FileKind::belongs(Kind kind, Group group)
{
    switch (group) {
    case Videos:
        return kind == Video;
    case Pictures:
        return kind == Picture;
    case Music:
        return kind == Sound;
    case Documents:
        return kind == Pdf || kind == Document || kind == Sheet || kind == Slides || kind == Text;
    default:
        return true;
    }
}

bool FileKind::hasThumb(const QString &name, Kind kind)
{
    return kind == Picture || kind == Video
            || (kind == Program && FilePaths::extension(name) == QLatin1String("exe"));
}

bool FileKind::neverStart(const QString &name)
{
    static const QSet<QString> risky = {
        "exe", "msi", "msp", "mst", "msix", "msixbundle", "appx", "appxbundle", "appinstaller", "apk", "dll", "sys",
        "com", "scr", "pif", "cpl", "gadget", "jar", "jnlp", "lnk", "url", "website", "scf", "library-ms",
        "search-ms", "settingcontent-ms", "application", "appref-ms", "bat", "cmd", "ps1", "ps1xml", "ps2",
        "psc1", "psm1", "psd1", "vb", "vbs", "vbe", "js", "jse", "ws", "wsf", "wsc", "wsh", "hta", "reg", "inf", "sct",
        "msc", "chm", "hlp", "sh", "bash", "zsh", "fish", "csh", "ksh", "run", "bin", "appimage", "desktop", "service",
        "command", "tool", "py", "pyw", "pyc", "pyz", "pl", "rb", "php", "lua", "deb", "rpm", "flatpakref", "flatpak",
        "snap", "xll", "xlam", "slk", "iqy", "ade", "adp", "mde", "accde", "diagcab", "theme", "themepack",
        "iso", "img", "vhd", "vhdx", "torrent", "rdp", "one",
    };
    return risky.contains(FilePaths::extension(name));
}

bool FileKind::looksLikeText(const QString &name)
{
    static const QSet<QString> plain = {
        "readme", "license", "licence", "makefile", "dockerfile", "changelog", "authors", "copying", ".gitignore",
        ".env", ".editorconfig", ".gitattributes", ".bashrc", ".profile",
    };
    return plain.contains(name.toLower());
}

FileKind::Way FileKind::way(const QString &name, bool folder)
{
    if (folder) {
        return OpenFolder;
    }
    switch (of(name)) {
    case Video:
        return PlayVideo;
    case Sound:
        return FilePaths::extension(name).startsWith(QLatin1String("mid")) ? OpenOutside : PlayMusic;
    case Picture:
        return ShowPicture;
    case Text:
        return ShowText;
    default:
        break;
    }
    if (looksLikeText(name)) {
        return ShowText;
    }
    return neverStart(name) ? NeverStart : OpenOutside;
}

QString FileKind::word(const QString &name, bool folder)
{
    auto say = [](const char *text) {
        return QCoreApplication::translate("Files", text);
    };
    if (folder) {
        return say(QT_TRANSLATE_NOOP("Files", "Folder"));
    }
    QString end = FilePaths::extension(name).toUpper();
    if (end.isEmpty() || end.size() > 8) {
        return say(QT_TRANSLATE_NOOP("Files", "File"));
    }
    QString pattern;
    switch (of(name)) {
    case Picture:
        pattern = say(QT_TRANSLATE_NOOP("Files", "%1 picture"));
        break;
    case Video:
        pattern = say(QT_TRANSLATE_NOOP("Files", "%1 video"));
        break;
    case Sound:
        pattern = say(QT_TRANSLATE_NOOP("Files", "%1 music"));
        break;
    case Pdf:
        return QStringLiteral("PDF");
    case Program:
        pattern = say(QT_TRANSLATE_NOOP("Files", "%1 program"));
        break;
    default:
        pattern = say(QT_TRANSLATE_NOOP("Files", "%1 file"));
        break;
    }
    return pattern.arg(end);
}

QString FileKind::icon(Kind kind)
{
    switch (kind) {
    case Folder:
        return QStringLiteral("folder");
    case Picture:
        return QStringLiteral("picture");
    case Video:
        return QStringLiteral("video");
    case Sound:
        return QStringLiteral("sound");
    case Pdf:
        return QStringLiteral("pdf");
    case Document:
    case Text:
        return QStringLiteral("text");
    case Sheet:
        return QStringLiteral("sheet");
    case Slides:
        return QStringLiteral("slides");
    case Archive:
        return QStringLiteral("archive");
    case Program:
        return QStringLiteral("program");
    default:
        return QStringLiteral("file");
    }
}

QString FileItem::path() const
{
    return FilePaths::join(folder, name);
}

FileItem FileItem::read(const QJsonObject &from, const QString &folder)
{
    FileItem item;
    item.name = from.value("n").toString();
    item.folder = from.contains("p") ? from.value("p").toString() : folder;
    item.isFolder = from.value("d").toInt() == 1;
    item.size = item.isFolder ? 0 : from.value("s").toInteger();
    item.modified = from.value("m").toInteger();
    item.hidden = from.value("h").toInt() == 1;
    item.link = from.value("l").toInt() == 1;
    item.cloud = from.value("c").toInt() == 1;
    item.kind = item.isFolder ? FileKind::Folder : FileKind::of(item.name);
    item.key = naturalKey(item.name);
    return item;
}

QString FileItem::naturalKey(const QString &name)
{
    QString key;
    key.reserve(name.size() + 8);
    QString low = name.toLower();
    for (qsizetype i = 0; i < low.size();) {
        QChar letter = low.at(i);
        if (letter < '0' || letter > '9') {
            key += letter;
            i++;
            continue;
        }
        qsizetype from = i;
        while (i < low.size() && low.at(i) >= '0' && low.at(i) <= '9') {
            i++;
        }
        while (from < i - 1 && low.at(from) == '0') {
            from++;
        }
        key += '0';
        key += QChar(ushort(i - from));
        key += QStringView(low).mid(from, i - from);
    }
    return key;
}

void FileOrder::sort(QList<FileItem> &items, Order order)
{
    std::sort(items.begin(), items.end(), [order](const FileItem &a, const FileItem &b) {
        if (a.isFolder != b.isFolder) {
            return a.isFolder;
        }
        switch (order) {
        case Newest:
            if (a.modified != b.modified) {
                return a.modified > b.modified;
            }
            break;
        case Oldest:
            if (a.modified != b.modified) {
                return a.modified < b.modified;
            }
            break;
        case Largest:
            if (a.size != b.size) {
                return a.size > b.size;
            }
            break;
        case Type:
            if (a.kind != b.kind) {
                return a.kind < b.kind;
            }
            if (!a.isFolder) {
                int ends = FilePaths::extension(a.name).compare(FilePaths::extension(b.name));
                if (ends != 0) {
                    return ends < 0;
                }
            }
            break;
        default:
            break;
        }
        int names = a.key.compare(b.key);
        if (names != 0) {
            return names < 0;
        }
        int raw = a.name.compare(b.name);
        return raw != 0 ? raw < 0 : a.folder < b.folder;
    });
}
