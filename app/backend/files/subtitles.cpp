#include "subtitles.h"

#include "filepaths.h"

#include <QCoreApplication>
#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QStringDecoder>

#include <algorithm>

QString Subtitles::decode(const QByteArray &data)
{
    auto known = QStringConverter::encodingForData(data);
    if (known) {
        QStringDecoder decoder(*known);
        return decoder(data);
    }
    QStringDecoder utf(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
    QString text = utf(data);
    if (!utf.hasError()) {
        return text;
    }
    QStringDecoder local(QStringConverter::System);
    text = local(data);
    if (local.isValid() && !local.hasError()) {
        return text;
    }
    return QString::fromLatin1(data);
}

static qint64 readTime(const QString &word)
{
    static const QRegularExpression pattern(QStringLiteral("^(?:(\\d+):)?(\\d{1,2}):(\\d{1,2})[,.](\\d{1,3})"));
    QRegularExpressionMatch match = pattern.match(word.trimmed());
    if (!match.hasMatch()) {
        return -1;
    }
    qint64 part = match.captured(4).leftJustified(3, '0').toLongLong();
    return ((match.captured(1).toLongLong() * 60 + match.captured(2).toLongLong()) * 60 + match.captured(3).toLongLong()) * 1000 + part;
}

QList<SubtitleLine> Subtitles::parse(const QString &text)
{
    static const QRegularExpression tags(QStringLiteral("<[^>]*>|\\{\\\\[^}]*\\}"));
    QList<SubtitleLine> lines;
    SubtitleLine now;
    bool open = false;
    QStringList words;

    auto close = [&]() {
        if (open && !words.isEmpty()) {
            now.text = words.join('\n');
            now.text.remove(tags);
            now.text.replace(QLatin1String("&amp;"), QLatin1String("&"));
            now.text.replace(QLatin1String("&lt;"), QLatin1String("<"));
            now.text.replace(QLatin1String("&gt;"), QLatin1String(">"));
            now.text.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
            now.text = now.text.trimmed();
            if (!now.text.isEmpty() && now.to > now.from) {
                lines.append(now);
            }
        }
        open = false;
        words.clear();
    };

    QString clean = text;
    clean.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    clean.replace('\r', '\n');
    const QStringList raw = clean.split('\n');
    for (const QString &line : raw) {
        qsizetype arrow = line.indexOf(QLatin1String("-->"));
        if (arrow > 0) {
            qint64 from = readTime(line.left(arrow));
            qint64 to = readTime(line.mid(arrow + 3));
            if (from >= 0 && to >= 0) {
                close();
                now = { from, to, {} };
                open = true;
                continue;
            }
        }
        if (line.trimmed().isEmpty()) {
            close();
            continue;
        }
        if (open) {
            words.append(line.trimmed());
        }
    }
    close();
    std::stable_sort(lines.begin(), lines.end(), [](const SubtitleLine &a, const SubtitleLine &b) {
        return a.from < b.from;
    });
    return lines;
}

static QLocale::Language languageOf(const QString &code)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 3, 0)
    return QLocale::codeToLanguage(code, QLocale::AnyLanguageCode);
#else
    static const QHash<QString, QString> two {
        { "ara", "ar" }, { "chi", "zh" }, { "cze", "cs" }, { "dan", "da" }, { "deu", "de" }, { "dut", "nl" },
        { "eng", "en" }, { "fin", "fi" }, { "fra", "fr" }, { "fre", "fr" }, { "ger", "de" }, { "gre", "el" },
        { "heb", "he" }, { "hin", "hi" }, { "hun", "hu" }, { "ind", "id" }, { "ita", "it" }, { "jpn", "ja" },
        { "kor", "ko" }, { "may", "ms" }, { "msa", "ms" }, { "nld", "nl" }, { "nor", "no" }, { "pol", "pl" },
        { "por", "pt" }, { "rum", "ro" }, { "rus", "ru" }, { "spa", "es" }, { "swe", "sv" }, { "tam", "ta" },
        { "tha", "th" }, { "tur", "tr" }, { "ukr", "uk" }, { "vie", "vi" }, { "zho", "zh" }
    };
    return QLocale(two.value(code, code)).language();
#endif
}

QString Subtitles::languageName(const QString &code)
{
    QString low = code.trimmed().toLower();
    if (low.isEmpty() || low == QLatin1String("und")) {
        return {};
    }
    QLocale::Language language = languageOf(low);
    if (language == QLocale::AnyLanguage || language == QLocale::C) {
        language = languageOf(low.section(QRegularExpression(QStringLiteral("[-_]")), 0, 0));
    }
    if (language == QLocale::AnyLanguage || language == QLocale::C) {
        return {};
    }
    return QLocale::languageToString(language);
}

QStringList Subtitles::ownLanguages()
{
    QStringList names;
    const QStringList codes = QLocale::system().uiLanguages() << QStringLiteral("en");
    for (const QString &code : codes) {
        QString name = languageName(code);
        if (!name.isEmpty() && !names.contains(name)) {
            names.append(name);
        }
    }
    return names;
}

QList<SubtitleFile> Subtitles::beside(const QString &video, const QStringList &names, const QStringList &languages)
{
    QString stem = FilePaths::stem(video).toLower();
    QList<SubtitleFile> found;
    for (const QString &name : names) {
        QString end = FilePaths::extension(name);
        if (end != QLatin1String("srt") && end != QLatin1String("vtt")) {
            continue;
        }
        QString front = FilePaths::stem(name);
        if (!front.startsWith(stem, Qt::CaseInsensitive)) {
            continue;
        }
        QString rest = front.mid(stem.size());
        if (!rest.isEmpty() && !QStringLiteral(".-_ ([").contains(rest.at(0))) {
            continue;
        }
        QString label;
        const QStringList words = rest.split(QRegularExpression(QStringLiteral("[.\\-_ ()\\[\\]]+")), Qt::SkipEmptyParts);
        for (const QString &word : words) {
            QString language = word.size() <= 3 ? languageName(word) : QString();
            if (language.isEmpty() && word.size() > 3) {
                for (int i = 2; i < QLocale::LastLanguage && language.isEmpty(); i++) {
                    if (QLocale::languageToString(QLocale::Language(i)).compare(word, Qt::CaseInsensitive) == 0) {
                        language = QLocale::languageToString(QLocale::Language(i));
                    }
                }
            }
            if (!language.isEmpty()) {
                label = language;
                break;
            }
        }
        if (label.isEmpty()) {
            label = rest.isEmpty() ? QCoreApplication::translate("Files", "From file") : words.join(' ');
        }
        found.append({ name, label });
    }
    auto rank = [&](const SubtitleFile &file) {
        if (FilePaths::stem(file.name).size() == stem.size()) {
            return -1;
        }
        int at = int(languages.indexOf(file.label));
        return at < 0 ? int(languages.size()) : at;
    };
    std::sort(found.begin(), found.end(), [&](const SubtitleFile &a, const SubtitleFile &b) {
        if (rank(a) != rank(b)) {
            return rank(a) < rank(b);
        }
        return a.name.size() != b.name.size() ? a.name.size() < b.name.size() : a.name < b.name;
    });
    return found;
}

void Subtitles::clear()
{
    m_Lines.clear();
    m_Longest = 0;
}

void Subtitles::set(const QList<SubtitleLine> &lines)
{
    m_Lines = lines;
    m_Longest = 0;
    for (const SubtitleLine &line : lines) {
        m_Longest = qMax(m_Longest, line.to - line.from);
    }
}

QString Subtitles::at(qint64 position) const
{
    auto after = std::upper_bound(m_Lines.begin(), m_Lines.end(), position, [](qint64 value, const SubtitleLine &line) {
        return value < line.from;
    });
    QStringList showing;
    for (auto line = after; line != m_Lines.begin();) {
        --line;
        if (position - line->from > m_Longest) {
            break;
        }
        if (position < line->to) {
            showing.prepend(line->text);
        }
    }
    return showing.join('\n');
}
