#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace FilePaths {

struct Crumb
{
    QString name;
    QString path;
};

QString join(const QString &folder, const QString &name);
bool isShare(const QString &path);
bool isRoot(const QString &path);
QString parent(const QString &path);
QString name(const QString &path);
QList<Crumb> crumbs(const QString &path);
QString extension(const QString &name);
QString stem(const QString &name);
QString nameProblem(const QString &name);
QString localName(const QString &name);
QString freeName(const QString &folder, const QString &name, const QStringList &taken = {});
bool same(const QString &first, const QString &second);
bool inside(const QString &path, const QString &folder);

}
