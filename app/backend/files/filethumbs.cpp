#include "filethumbs.h"

#include "filestream.h"

#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QThreadPool>

QString FilePictureId::text() const
{
    return uuid + '/' + QString::number(size) + '/' + QString::number(modified) + '/'
            + QString::fromLatin1(path.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

FilePictureId FilePictureId::read(const QString &text)
{
    FilePictureId id;
    QStringList parts = text.split('/');
    if (parts.size() == 4) {
        id.uuid = parts[0];
        id.size = parts[1].toLongLong();
        id.modified = parts[2].toLongLong();
        id.path = QString::fromUtf8(QByteArray::fromBase64(parts[3].toLatin1(), QByteArray::Base64UrlEncoding));
    }
    return id;
}

FileThumbs *FileThumbs::get()
{
    static FileThumbs thumbs;
    return &thumbs;
}

FileThumbs::FileThumbs()
    : m_Kept(MOST_MEMORY)
{
    m_Crew = std::make_unique<FileCrew>(QStringLiteral("File pictures"), LANES, [this](FileWire &wire, int) {
        return step(wire);
    });
}

QString FileThumbs::key(const FilePictureId &id, int side)
{
    return id.text() + '/' + QString::number(side);
}

bool FileThumbs::find(const FilePictureId &id, int side, QImage *image)
{
    QMutexLocker locker(&m_Mutex);
    if (QImage *kept = m_Kept.object(key(id, side))) {
        *image = *kept;
        return true;
    }
    return m_Without.contains(id.text());
}

void FileThumbs::ask(const Wish &wish)
{
    {
        QMutexLocker locker(&m_Mutex);
        if (!m_Crew) {
            locker.unlock();
            wish.done({});
            return;
        }
        m_Wishes.append(wish);
        while (m_Wishes.size() > 400) {
            Wish old = m_Wishes.takeFirst();
            locker.unlock();
            old.done({});
            locker.relock();
        }
    }
    m_Crew->wake();
}

QImage FileThumbs::rounded(const QImage &image)
{
    if (image.isNull()) {
        return image;
    }
    QImage soft(image.size(), QImage::Format_ARGB32_Premultiplied);
    soft.fill(Qt::transparent);
    qreal radius = qMax(image.width(), image.height()) * 0.05;
    QPainterPath shape;
    shape.addRoundedRect(QRectF(QPointF(0, 0), QSizeF(image.size())), radius, radius);
    QPainter painter(&soft);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QBrush(image));
    painter.drawPath(shape);
    return soft;
}

QImage FileThumbs::fetch(FileWire &wire, const FilePictureId &id, int side, const FileTokenPtr &token, QString *problem)
{
    FileCallResult result = fileCall(wire, FileLinks::get()->link(id.uuid), token, "GET", "thumb",
                                     WireQuery().add("path", id.path).add("size", side));
    *problem = result.problem;
    return result.ok() ? QImage::fromData(result.body) : QImage();
}

int FileThumbs::step(FileWire &wire)
{
    Wish wish;
    {
        QMutexLocker locker(&m_Mutex);
        while (!m_Wishes.isEmpty() && m_Wishes.last().token->off()) {
            Wish old = m_Wishes.takeLast();
            locker.unlock();
            old.done({});
            locker.relock();
        }
        if (m_Wishes.isEmpty()) {
            return FileCrew::SLEEP;
        }
        wish = m_Wishes.takeLast();
    }

    QImage image;
    if (!find(wish.id, wish.side, &image)) {
        QString problem;
        image = rounded(fetch(wire, wish.id, wish.side, wish.token, &problem));
        QMutexLocker locker(&m_Mutex);
        if (!image.isNull()) {
            m_Kept.insert(key(wish.id, wish.side), new QImage(image), int(image.sizeInBytes()));
        }
        else if (problem == QLatin1String("no_thumb") || problem.isEmpty()) {
            if (m_Without.size() > 5000) {
                m_Without.clear();
            }
            m_Without.insert(wish.id.text());
        }
    }
    wish.done(image);
    return 0;
}

void FileThumbs::halt()
{
    std::unique_ptr<FileCrew> crew;
    QList<Wish> wishes;
    {
        QMutexLocker locker(&m_Mutex);
        crew = std::move(m_Crew);
        wishes = std::move(m_Wishes);
        m_Wishes.clear();
    }
    crew.reset();
    for (const Wish &wish : wishes) {
        wish.done({});
    }
}

class FilePictureResponse : public QQuickImageResponse
{
public:
    explicit FilePictureResponse(bool quiet)
        : m_Quiet(quiet)
    {
    }

    QQuickTextureFactory *textureFactory() const override
    {
        return QQuickTextureFactory::textureFactoryForImage(m_Image);
    }

    QString errorString() const override
    {
        return m_Image.isNull() ? QStringLiteral("no picture") : QString();
    }

    void cancel() override
    {
        m_Token->cancel();
    }

    void give(const QImage &image)
    {
        m_Image = image;
        if (m_Image.isNull() && m_Quiet) {
            m_Image = QImage(1, 1, QImage::Format_ARGB32_Premultiplied);
            m_Image.fill(Qt::transparent);
        }
        emit finished();
    }

    FileTokenPtr token() const
    {
        return m_Token;
    }

private:
    bool m_Quiet;
    QImage m_Image;
    FileTokenPtr m_Token = newFileToken();
};

QQuickImageResponse *FileThumbProvider::requestImageResponse(const QString &text, const QSize &wanted)
{
    auto response = new FilePictureResponse(true);
    int longest = qMax(wanted.width(), wanted.height());
    int side = longest <= 0 ? 256 : longest <= 128 ? 128 : longest <= 256 ? 256 : longest <= 512 ? 512 : 1024;
    FileThumbs::Wish wish;
    wish.id = FilePictureId::read(text);
    wish.side = side;
    wish.token = response->token();
    wish.done = [response](const QImage &image) {
        response->give(image);
    };

    QImage image;
    if (wish.id.path.isEmpty() || FileThumbs::get()->find(wish.id, side, &image)) {
        QMetaObject::invokeMethod(response, [response, image]() {
            response->give(image);
        }, Qt::QueuedConnection);
        return response;
    }
    FileThumbs::get()->ask(wish);
    return response;
}

QImage FilePictureProvider::decode(const QByteArray &data)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    if (size.isValid()) {
        bool drawing = reader.format().startsWith("svg");
        if (drawing || qMax(size.width(), size.height()) > LONGEST) {
            reader.setScaledSize(size.scaled(drawing ? 2048 : LONGEST, drawing ? 2048 : LONGEST, Qt::KeepAspectRatio));
        }
    }
    QImage image = reader.read();
    if (!image.isNull() && qMax(image.width(), image.height()) > LONGEST) {
        image = image.scaled(LONGEST, LONGEST, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return image;
}

QQuickImageResponse *FilePictureProvider::requestImageResponse(const QString &text, const QSize &)
{
    static constexpr qint64 LARGEST = 160 * 1024 * 1024;
    auto response = new FilePictureResponse(false);
    FilePictureId id = FilePictureId::read(text);
    FileTokenPtr token = response->token();
    QThreadPool::globalInstance()->start([response, id, token]() {
        QImage image;
        if (id.size > 0 && id.size <= LARGEST) {
            FileStream stream(id.uuid, id.path, id.size);
            QByteArray data(stream.size(), Qt::Uninitialized);
            qint64 at = 0;
            while (at < data.size() && !token->off()) {
                qint64 count = stream.read(at, data.data() + at, data.size() - at);
                if (count <= 0) {
                    break;
                }
                at += count;
            }
            if (at == data.size() && !token->off()) {
                image = decode(data);
            }
        }
        if (image.isNull() && !token->off()) {
            FileWire wire;
            QString problem;
            image = FileThumbs::fetch(wire, id, 1024, token, &problem);
        }
        response->give(image);
    });
    return response;
}
