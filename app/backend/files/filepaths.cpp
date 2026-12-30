#include "filepaths.h"

#include <QDir>
#include <QFileInfo>

namespace FilePaths {

static const QString BAD_LETTERS = QStringLiteral("<>:\"/\\|?*");

static bool isDriveLetter(const QString &path)
{
    return path.size() >= 2 && path.at(1) == ':' && path.at(0).isLetter();
}

QString join(const QString &folder, const QString &name)
{
    return folder.endsWith('\\') ? folder + name : folder + '\\' + name;
}

bool isShare(const QString &path)
{
    return path.startsWith(QLatin1String("\\\\"));
}

static QStringList shareParts(const QString &path)
{
    return path.mid(2).split('\\', Qt::SkipEmptyParts);
}

bool isRoot(const QString &path)
{
    if (isShare(path)) {
        return shareParts(path).size() <= 2;
    }
    return isDriveLetter(path) && path.size() <= 3;
}

QString parent(const QString &path)
{
    if (path.isEmpty() || isRoot(path)) {
        return {};
    }
    QString trimmed = path.endsWith('\\') ? path.chopped(1) : path;
    qsizetype cut = trimmed.lastIndexOf('\\');
    if (cut < 0) {
        return {};
    }
    if (cut == 2 && isDriveLetter(trimmed)) {
        return trimmed.left(3);
    }
    return trimmed.left(cut);
}

QString name(const QString &path)
{
    if (isShare(path) && isRoot(path)) {
        return path;
    }
    if (isRoot(path)) {
        return path.left(2);
    }
    QString trimmed = path.endsWith('\\') ? path.chopped(1) : path;
    return trimmed.mid(trimmed.lastIndexOf('\\') + 1);
}

QList<Crumb> crumbs(const QString &path)
{
    QList<Crumb> all;
    for (QString at = path; !at.isEmpty(); at = parent(at)) {
        all.prepend({ name(at), at });
    }
    return all;
}

QString extension(const QString &name)
{
    qsizetype dot = name.lastIndexOf('.');
    if (dot <= 0 || dot == name.size() - 1) {
        return {};
    }
    return name.mid(dot + 1).toLower();
}

QString stem(const QString &name)
{
    qsizetype dot = name.lastIndexOf('.');
    return dot <= 0 || dot == name.size() - 1 ? name : name.left(dot);
}

QString nameProblem(const QString &name)
{
    if (name.trimmed().isEmpty()) {
        return QStringLiteral("empty");
    }
    for (QChar letter : name) {
        if (letter.unicode() < 32 || BAD_LETTERS.contains(letter)) {
            return QStringLiteral("letters");
        }
    }
    if (name.startsWith(' ') || name.endsWith(' ') || name.endsWith('.')) {
        return QStringLiteral("ends");
    }
    if (name.size() > 240) {
        return QStringLiteral("long");
    }
    static const QStringList reserved = {
        "con", "prn", "aux", "nul",
        "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
        "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
    };
    if (reserved.contains(name.section('.', 0, 0).toLower())) {
        return QStringLiteral("reserved");
    }
    return {};
}

QString localName(const QString &name)
{
    QString clean;
    for (QChar letter : name) {
        clean += letter.unicode() < 32 || BAD_LETTERS.contains(letter) ? QChar('_') : letter;
    }
    while (clean.endsWith('.') || clean.endsWith(' ')) {
        clean.chop(1);
    }
    while (clean.startsWith(' ')) {
        clean.remove(0, 1);
    }
    if (clean.isEmpty() || nameProblem(clean) == QLatin1String("reserved")) {
        clean.prepend('_');
    }
    while (clean.toUtf8().size() > 230) {
        QString end = extension(clean);
        QString front = stem(clean);
        if (front.size() < 2 || end.size() > 40) {
            clean.chop(1);
            continue;
        }
        front.chop(1);
        if (front.back().isHighSurrogate()) {
            front.chop(1);
        }
        clean = end.isEmpty() ? front : front + '.' + end;
    }
    return clean;
}

QString freeName(const QString &folder, const QString &name, const QStringList &taken)
{
    QDir dir(folder);
    auto used = [&](const QString &option) {
        QFileInfo info(dir.filePath(option));
        return info.exists() || info.isSymLink() || taken.contains(option, Qt::CaseInsensitive);
    };
    if (!used(name)) {
        return name;
    }

    QString end = extension(name);
    QString front = end.isEmpty() ? name : name.left(name.size() - end.size() - 1);
    QString tail = end.isEmpty() ? QString() : name.mid(front.size());
    for (int number = 2;; number++) {
        QString option = QStringLiteral("%1 (%2)%3").arg(front).arg(number).arg(tail);
        if (!used(option)) {
            return option;
        }
    }
}

static QString plain(const QString &path)
{
    return path.size() > 3 && path.endsWith('\\') ? path.chopped(1) : path;
}

bool same(const QString &first, const QString &second)
{
    return plain(first).compare(plain(second), Qt::CaseInsensitive) == 0;
}

bool inside(const QString &path, const QString &folder)
{
    QString base = plain(folder);
    if (!base.endsWith('\\')) {
        base += '\\';
    }
    return path.startsWith(base, Qt::CaseInsensitive);
}

}
