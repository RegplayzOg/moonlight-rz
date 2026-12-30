#include "filetext.h"

#include "filecaller.h"
#include "filerange.h"
#include "filewords.h"

#include <QClipboard>
#include <QGuiApplication>

class TextSink : public RangeSink
{
public:
    bool opened(const RangeTold &told) override
    {
        m_Told = told;
        return true;
    }

    char *room(qint64 *most) override
    {
        *most = sizeof(m_Piece);
        return m_Piece;
    }

    bool took(qint64 count) override
    {
        m_Data.append(m_Piece, count);
        return true;
    }

    RangeTold m_Told;
    QByteArray m_Data;

private:
    char m_Piece[16 * 1024];
};

FileText::FileText(QObject *parent)
    : QObject(parent)
{
}

FileText::~FileText()
{
    if (m_Loading) {
        m_Loading->cancel();
    }
}

QString FileText::shown() const
{
    return tr("%1 of %2").arg(FileWords::size(m_At), FileWords::size(m_Size));
}

void FileText::load(const QString &uuid, const QString &path, double size)
{
    if (m_Loading) {
        m_Loading->cancel();
        m_Loading.reset();
    }
    m_Uuid = uuid;
    m_Path = path;
    m_Size = qint64(size);
    m_At = 0;
    m_Etag.clear();
    m_Text.clear();
    m_Problem.clear();
    m_Known = false;
    m_Decoder = QStringDecoder();
    emit textChanged();
    loadMore();
}

void FileText::loadMore()
{
    if (m_Loading) {
        return;
    }
    m_Problem.clear();
    RangeAsk ask;
    ask.link = FileLinks::get()->link(m_Uuid);
    ask.path = m_Path;
    ask.etag = m_Etag;
    ask.from = m_At;
    ask.to = m_At + STEP;
    auto sink = std::make_shared<TextSink>();
    auto problem = std::make_shared<QString>();
    m_Loading = FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        RangeAsk mine = ask;
        mine.token = token;
        *problem = fetchRange(wire, mine, *sink);
    }, [this, sink, problem]() {
        m_Loading.reset();
        m_Problem = *problem;
        if (problem->isEmpty()) {
            m_Size = sink->m_Told.size;
            m_Etag = sink->m_Told.etag;
            m_At += sink->m_Data.size();
            take(sink->m_Data);
        }
        emit changed();
    });
    emit changed();
}

void FileText::take(const QByteArray &data)
{
    if (!m_Known) {
        m_Known = true;
        auto found = QStringConverter::encodingForData(data);
        if (!found) {
            QStringDecoder probe(QStringConverter::Utf8, QStringConverter::Flag::Default);
            QString trial = probe(data);
            Q_UNUSED(trial)
            found = probe.hasError() ? QStringConverter::System : QStringConverter::Utf8;
            if (*found == QStringConverter::System) {
                QStringDecoder local(QStringConverter::System);
                QString again = local(data);
                Q_UNUSED(again)
                if (!local.isValid() || local.hasError()) {
                    found = QStringConverter::Latin1;
                }
            }
        }
        m_Decoder = QStringDecoder(*found);
    }
    QString piece = m_Decoder(data);
    piece.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    piece.replace('\r', '\n');
    piece.replace(QChar(0), QChar(0x2400));
    bool first = m_Text.isEmpty();
    m_Text += piece;
    if (first) {
        emit textChanged();
    }
    else {
        emit added(piece);
    }
}

void FileText::copy(const QString &text) const
{
    QGuiApplication::clipboard()->setText(text);
}
