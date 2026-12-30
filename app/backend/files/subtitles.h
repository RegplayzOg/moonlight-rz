#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

struct SubtitleLine
{
    qint64 from = 0;
    qint64 to = 0;
    QString text;
};

struct SubtitleFile
{
    QString name;
    QString label;
};

class Subtitles
{
public:
    static QString decode(const QByteArray &data);
    static QList<SubtitleLine> parse(const QString &text);
    static QList<SubtitleFile> beside(const QString &video, const QStringList &names, const QStringList &languages = {});
    static QString languageName(const QString &code);
    static QStringList ownLanguages();

    void clear();
    void set(const QList<SubtitleLine> &lines);
    QString at(qint64 position) const;

private:
    QList<SubtitleLine> m_Lines;
    qint64 m_Longest = 0;
};
