#include "fileplayer.h"

#include "filecaller.h"
#include "fileitem.h"
#include "filememory.h"
#include "filepaths.h"
#include "files.h"
#include "filestream.h"
#include "filethumbs.h"
#include "filewords.h"

#include <QFile>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QThreadPool>

#include <algorithm>
#include <numeric>

#ifdef HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioOutput>
#include <QMediaMetaData>
#include <QMediaPlayer>
#include <QVideoFrame>
#include <QVideoSink>
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
#include <QAudioBufferOutput>
#endif
#endif

static bool s_Silent = false;

FilePlayer::FilePlayer(QObject *parent)
    : QObject(parent)
{
    m_Volume = qBound(0.0, FileMemory::value("volume", 1.0).toDouble(), 1.0);
    m_Muted = FileMemory::value("muted", false).toBool();
    m_Repeat = qBound(0, FileMemory::value("repeat", 0).toInt(), 2);
    m_Shuffle = FileMemory::value("shuffle", false).toBool();
    m_Timer.setInterval(100);
    connect(&m_Timer, &QTimer::timeout, this, &FilePlayer::tick);
}

FilePlayer::~FilePlayer()
{
    remember();
    release();
}

bool FilePlayer::available()
{
#ifdef HAVE_MULTIMEDIA
    return true;
#else
    return false;
#endif
}

void FilePlayer::setSilent(bool silent)
{
    s_Silent = silent;
}

QString FilePlayer::name() const
{
    return item().value("name").toString();
}

QString FilePlayer::title() const
{
    return m_Title.isEmpty() || m_Video ? FilePaths::stem(name()) : m_Title;
}

QString FilePlayer::cover() const
{
    QMutexLocker locker(&m_CoverLock);
    return m_Cover.isNull() ? QString() : QStringLiteral("image://filecover/%1").arg(m_CoverNumber);
}

QImage FilePlayer::coverImage() const
{
    QMutexLocker locker(&m_CoverLock);
    return m_Cover;
}

void FilePlayer::open(const QString &uuid, const QVariantList &queue, int index, bool video)
{
    if (!available() || index < 0 || index >= queue.size()) {
        return;
    }
    if (active() && !m_Video && !video && uuid == m_Uuid && m_Problem.isEmpty()
            && item().value("path") == queue[index].toMap().value("path")) {
        m_Queue = queue;
        m_Index = index;
        reshuffle();
        emit queueChanged();
        play();
        return;
    }
    remember();
    m_Uuid = uuid;
    m_Queue = queue;
    m_Index = index;
    m_Video = video;
    m_Rate = 1;
    reshuffle();
    start(-1);
}

void FilePlayer::playAt(int index)
{
    if (index >= 0 && index < m_Queue.size()) {
        remember();
        m_Index = index;
        start(-1);
    }
}

void FilePlayer::retry()
{
    if (active()) {
        start(qMax(0.0, m_Shown));
    }
}

void FilePlayer::play()
{
    if (!active() || !m_Problem.isEmpty()) {
        return;
    }
    if (m_Ended) {
        start(0);
        return;
    }
    m_Wanted = true;
#ifdef HAVE_MULTIMEDIA
    if (m_Player && m_Loaded && !m_Held) {
        m_Player->play();
    }
#endif
    m_Awake.set(m_Video);
    m_Timer.start();
    emit stateChanged();
}

void FilePlayer::pause()
{
    m_Wanted = false;
#ifdef HAVE_MULTIMEDIA
    if (m_Player && m_Loaded) {
        m_Player->pause();
    }
#endif
    m_Awake.set(false);
    remember();
    emit stateChanged();
}

void FilePlayer::toggle()
{
    if (playing()) {
        pause();
    }
    else {
        play();
    }
}

void FilePlayer::close()
{
    if (!active()) {
        return;
    }
    remember();
    release();
    m_Index = -1;
    m_Queue.clear();
    m_Mixed.clear();
    m_Wanted = false;
    m_Ended = false;
    m_Problem.clear();
    emit itemChanged();
    emit queueChanged();
    emit stateChanged();
}

void FilePlayer::step(double milliseconds)
{
    seek(position() + milliseconds);
}

bool FilePlayer::hasNext() const
{
    return following(1) >= 0;
}

bool FilePlayer::hasPrevious() const
{
    return following(-1) >= 0;
}

int FilePlayer::following(int direction) const
{
    if (!active()) {
        return -1;
    }
    int count = int(m_Queue.size());
    bool mixed = m_Shuffle && !m_Video && m_Mixed.size() == count;
    int at = mixed ? int(m_Mixed.indexOf(m_Index)) : m_Index;
    int to = at + direction;
    if (to < 0 || to >= count) {
        if (m_Video || m_Repeat != 1 || count < 2) {
            return -1;
        }
        to = (to + count) % count;
    }
    return mixed ? m_Mixed[to] : to;
}

void FilePlayer::next()
{
    int to = following(1);
    if (to >= 0) {
        playAt(to);
    }
}

void FilePlayer::previous()
{
    int to = following(-1);
    if ((!m_Video && position() > 4000) || to < 0) {
        seek(0);
        return;
    }
    playAt(to);
}

void FilePlayer::reshuffle()
{
    m_Mixed.resize(m_Queue.size());
    std::iota(m_Mixed.begin(), m_Mixed.end(), 0);
    std::shuffle(m_Mixed.begin(), m_Mixed.end(), *QRandomGenerator::global());
    if (m_Index >= 0) {
        m_Mixed.removeOne(m_Index);
        m_Mixed.prepend(m_Index);
    }
}

void FilePlayer::setRepeat(int repeat)
{
    m_Repeat = repeat % 3;
    FileMemory::setValue("repeat", m_Repeat);
    emit queueChanged();
}

void FilePlayer::setShuffle(bool shuffle)
{
    m_Shuffle = shuffle;
    FileMemory::setValue("shuffle", shuffle);
    reshuffle();
    emit queueChanged();
}

void FilePlayer::setVolume(double volume)
{
    m_Volume = qBound(0.0, volume, 1.0);
    if (m_Volume > 0 && m_Muted) {
        m_Muted = false;
        FileMemory::setValue("muted", false);
    }
    FileMemory::setValue("volume", m_Volume);
    applySound();
    emit soundChanged();
}

void FilePlayer::setMuted(bool muted)
{
    m_Muted = muted;
    FileMemory::setValue("muted", muted);
    applySound();
    emit soundChanged();
}

void FilePlayer::remember()
{
    if (!active() || !m_Loaded) {
        return;
    }
    static constexpr double WORTH_MS = 3 * 60 * 1000;
    static constexpr double LONG_SOUND_MS = 20 * 60 * 1000;
    double whole = duration();
    double at = position();
    if (whole < (m_Video ? WORTH_MS : LONG_SOUND_MS)) {
        return;
    }
    bool keep = !m_Ended && at > 20000 && at < whole * 0.96;
    FileMemory::setPlace(m_Uuid, item().value("path").toString(), item().value("size").toLongLong(), keep ? qint64(at) : 0);
}

void FilePlayer::fail()
{
    QString code = m_Stream ? m_Stream->problem() : QString();
    m_Problem = code.isEmpty() ? QStringLiteral("cant_play") : code;
    m_Waiting = false;
    m_StartAt = qMax(0.0, m_Shown);
    release();
    emit stateChanged();
    emit positionChanged();
}

int FilePlayer::insideSubtitles() const
{
#ifdef HAVE_MULTIMEDIA
    return m_Player ? int(m_Player->subtitleTracks().size()) : 0;
#else
    return 0;
#endif
}

void FilePlayer::lookForSubtitles()
{
    QString path = item().value("path").toString();
    QString folder = FilePaths::parent(path);
    QString video = FilePaths::name(path);
    PcLink link = FileLinks::get()->link(m_Uuid);
    auto found = std::make_shared<QList<SubtitleFile>>();
    FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        FileCallResult result = fileCall(wire, link, token, "GET", "list", WireQuery().add("path", folder));
        if (result.ok()) {
            QStringList names;
            const QJsonArray items = result.json().value("items").toArray();
            for (const QJsonValue &one : items) {
                names.append(one.toObject().value("n").toString());
            }
            *found = Subtitles::beside(video, names, Subtitles::ownLanguages());
        }
    }, [this, path, found]() {
        if (item().value("path").toString() != path || found->isEmpty()) {
            return;
        }
        for (const SubtitleFile &file : *found) {
            m_Outside.append({ file.name, file.label, false, {} });
        }
        emit tracksChanged();
        if (m_SubtitleTrack < 0 && FileMemory::value("subtitles", true).toBool()) {
            setSubtitleTrack(insideSubtitles());
        }
    });
}

void FilePlayer::readSubtitles(int index)
{
    if (m_Outside[index].loaded) {
        m_Subtitles.set(m_Outside[index].lines);
        showSubtitle();
        return;
    }
    QString video = item().value("path").toString();
    QString path = FilePaths::join(FilePaths::parent(video), m_Outside[index].name);
    PcLink link = FileLinks::get()->link(m_Uuid);
    auto lines = std::make_shared<QList<SubtitleLine>>();
    FileCaller::get()->run(this, [=](FileWire &wire, const FileTokenPtr &token) {
        FileCallResult result = fileCall(wire, link, token, "GET", "get", WireQuery().add("path", path));
        if (result.ok() && result.body.size() < 8 * 1024 * 1024) {
            *lines = Subtitles::parse(Subtitles::decode(result.body));
        }
    }, [this, video, index, lines]() {
        if (item().value("path").toString() != video || index >= m_Outside.size()) {
            return;
        }
        m_Outside[index].loaded = true;
        m_Outside[index].lines = *lines;
        if (m_SubtitleTrack == insideSubtitles() + index) {
            m_Subtitles.set(*lines);
            showSubtitle();
        }
    });
}

void FilePlayer::showSubtitle()
{
    QString text = m_Subtitles.at(qint64(position()));
    if (text != m_Subtitle) {
        m_Subtitle = text;
        emit subtitleChanged();
    }
}

void FilePlayer::setSubtitleTrack(int track)
{
    int inside = insideSubtitles();
    m_SubtitleTrack = track < 0 || track >= inside + m_Outside.size() ? -1 : track;
    FileMemory::setValue("subtitles", m_SubtitleTrack >= 0);
    m_Subtitles.clear();
#ifdef HAVE_MULTIMEDIA
    if (m_Player && inside > 0) {
        m_Player->setActiveSubtitleTrack(m_SubtitleTrack < inside ? m_SubtitleTrack : -1);
    }
#endif
    if (m_SubtitleTrack >= inside) {
        readSubtitles(m_SubtitleTrack - inside);
    }
    showSubtitle();
    emit tracksChanged();
}

#ifdef HAVE_MULTIMEDIA

static QString trackName(const QMediaMetaData &data, int number, const QString &pattern)
{
    QString title = data.stringValue(QMediaMetaData::Title).trimmed();
    QLocale::Language language = data.value(QMediaMetaData::Language).value<QLocale::Language>();
    QString spoken = language != QLocale::AnyLanguage && language != QLocale::C ? QLocale::languageToString(language) : QString();
    if (!title.isEmpty() && !spoken.isEmpty() && !title.contains(spoken, Qt::CaseInsensitive)) {
        return spoken + QStringLiteral(" - ") + title;
    }
    return !title.isEmpty() ? title : !spoken.isEmpty() ? spoken : pattern.arg(number);
}

bool FilePlayer::hasPicture() const
{
    return m_Player && m_Player->hasVideo();
}

double FilePlayer::position() const
{
    return m_Loaded && m_Player ? double(m_Player->position()) : qMax(0.0, m_StartAt);
}

double FilePlayer::duration() const
{
    return m_Loaded && m_Player ? double(m_Player->duration()) : 0;
}

QStringList FilePlayer::soundTracks() const
{
    QStringList names;
    if (m_Player && m_Loaded) {
        const QList<QMediaMetaData> tracks = m_Player->audioTracks();
        for (const QMediaMetaData &track : tracks) {
            names.append(trackName(track, int(names.size()) + 1, tr("Sound %1")));
        }
    }
    return names;
}

int FilePlayer::soundTrack() const
{
    return m_Player && m_Loaded ? m_Player->activeAudioTrack() : -1;
}

void FilePlayer::setSoundTrack(int track)
{
    if (m_Player && m_Loaded) {
        m_Player->setActiveAudioTrack(track);
        emit tracksChanged();
    }
}

QStringList FilePlayer::subtitleTracks() const
{
    QStringList names;
    if (m_Player && m_Loaded) {
        const QList<QMediaMetaData> tracks = m_Player->subtitleTracks();
        for (const QMediaMetaData &track : tracks) {
            names.append(trackName(track, int(names.size()) + 1, tr("Subtitles %1")));
        }
    }
    for (const Outside &outside : m_Outside) {
        names.append(outside.label);
    }
    return names;
}

void FilePlayer::setRate(double rate)
{
    m_Rate = rate;
    if (m_Player) {
        m_Player->setPlaybackRate(rate);
    }
    emit soundChanged();
}

void FilePlayer::applySound()
{
    if (m_Audio) {
        m_Audio->setVolume(float(QAudio::convertVolume(m_Volume, QAudio::LogarithmicVolumeScale, QAudio::LinearVolumeScale)));
        m_Audio->setMuted(m_Muted);
    }
}

void FilePlayer::setPicture(QObject *sink)
{
    m_Sink = qobject_cast<QVideoSink *>(sink);
    if (m_Sink) {
        connect(m_Sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
            if (frame.isValid()) {
                m_Frames++;
            }
        }, Qt::DirectConnection);
    }
    if (m_Player) {
        m_Player->setVideoSink(m_Sink);
    }
}

void FilePlayer::dropPicture(QObject *sink)
{
    if (m_Sink && m_Sink == sink) {
        disconnect(m_Sink, nullptr, this, nullptr);
        if (m_Player) {
            m_Player->setVideoSink(nullptr);
        }
        m_Sink = nullptr;
    }
}

void FilePlayer::release()
{
    m_Timer.stop();
    m_Awake.set(false);
    m_Loaded = false;
    m_Held = false;
    if (m_Stream) {
        m_Stream->close();
    }
    if (m_Player) {
        m_Player->disconnect(this);
        m_Player->setVideoSink(nullptr);
        m_Player->setSource(QUrl());
        delete m_Player;
        m_Player = nullptr;
        m_Audio = nullptr;
    }
    delete m_Device;
    m_Device = nullptr;
    if (m_Stream) {
        QThreadPool::globalInstance()->start([stream = std::move(m_Stream)]() {});
        m_Stream.reset();
    }
}

void FilePlayer::start(double from)
{
    release();
    QVariantMap file = item();
    QString path = file.value("path").toString();
    qint64 size = file.value("size").toLongLong();
    m_Problem.clear();
    m_Title.clear();
    m_Artist.clear();
    m_Album.clear();
    {
        QMutexLocker locker(&m_CoverLock);
        m_Cover = QImage();
    }
    m_Outside.clear();
    m_SubtitleTrack = -1;
    m_Subtitles.clear();
    m_Subtitle.clear();
    m_Ended = false;
    m_Wanted = true;
    m_Waiting = true;
    m_StillTicks = 0;
    m_Shown = -1;
    m_StartAt = from >= 0 ? from : double(FileMemory::place(m_Uuid, path, size));
    bool goesOn = from < 0 && m_StartAt > 0;

    m_Player = new QMediaPlayer(this);
    if (s_Silent) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        m_Player->setAudioBufferOutput(new QAudioBufferOutput(m_Player));
#endif
    }
    else {
        m_Audio = new QAudioOutput(m_Player);
        m_Player->setAudioOutput(m_Audio);
        applySound();
    }
    m_Player->setVideoSink(m_Sink);
    m_Player->setPlaybackRate(m_Rate);
    connect(m_Player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (status == QMediaPlayer::LoadedMedia && !m_Loaded) {
            loaded();
        }
        else if (status == QMediaPlayer::InvalidMedia) {
            QTimer::singleShot(0, this, &FilePlayer::fail);
        }
        else if (status == QMediaPlayer::EndOfMedia) {
            QTimer::singleShot(0, this, &FilePlayer::reachedEnd);
        }
    });
    connect(m_Player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error error) {
        if (error != QMediaPlayer::NoError) {
            QMediaPlayer *player = m_Player;
            QTimer::singleShot(0, this, [this, player]() {
                if (player == m_Player && m_Player) {
                    fail();
                }
            });
        }
    });
    connect(m_Player, &QMediaPlayer::tracksChanged, this, &FilePlayer::tracksChanged);
    connect(m_Player, &QMediaPlayer::durationChanged, this, &FilePlayer::detailsChanged);

    if (m_Uuid.isEmpty()) {
        m_Device = new QFile(path);
        m_Device->open(QIODevice::ReadOnly);
    }
    else {
        m_Stream = std::make_shared<FileStream>(m_Uuid, path, size);
        m_Device = new FileDevice(m_Stream);
    }
    m_Player->setSourceDevice(m_Device, QUrl(QStringLiteral("media.") + FilePaths::extension(path)));
    m_Timer.start();
    m_Awake.set(m_Video);
    emit itemChanged();
    emit detailsChanged();
    emit queueChanged();
    emit tracksChanged();
    emit subtitleChanged();
    emit soundChanged();
    emit stateChanged();
    emit positionChanged();
    if (m_Video && m_Stream) {
        lookForSubtitles();
    }
    if (goesOn) {
        emit continued(m_StartAt);
    }
}

void FilePlayer::loaded()
{
    if (!m_Player->hasVideo() && !m_Player->hasAudio()) {
        QTimer::singleShot(0, this, &FilePlayer::fail);
        return;
    }
    m_Loaded = true;
    QMediaMetaData data = m_Player->metaData();
    m_Title = data.stringValue(QMediaMetaData::Title).trimmed();
    m_Artist = data.stringValue(QMediaMetaData::ContributingArtist).trimmed();
    if (m_Artist.isEmpty()) {
        m_Artist = data.stringValue(QMediaMetaData::AlbumArtist).trimmed();
    }
    if (m_Artist.isEmpty()) {
        m_Artist = data.stringValue(QMediaMetaData::Author).trimmed();
    }
    m_Album = data.stringValue(QMediaMetaData::AlbumTitle).trimmed();
    QImage cover = data.value(QMediaMetaData::CoverArtImage).value<QImage>();
    if (cover.isNull()) {
        cover = data.value(QMediaMetaData::ThumbnailImage).value<QImage>();
    }
    {
        QMutexLocker locker(&m_CoverLock);
        m_Cover = cover;
        m_CoverNumber++;
    }
    double whole = double(m_Player->duration());
    if (m_StartAt > 0 && m_StartAt < whole) {
        m_Player->setPosition(qint64(m_StartAt));
    }
    if (m_Wanted) {
        m_Player->play();
    }
    else if (m_Video) {
        m_Player->pause();
    }
    if (m_Video && insideSubtitles() > 0 && m_SubtitleTrack >= 0) {
        setSubtitleTrack(m_SubtitleTrack + insideSubtitles());
    }
    emit detailsChanged();
    emit tracksChanged();
    emit stateChanged();
}

void FilePlayer::reachedEnd()
{
    if (!m_Player) {
        return;
    }
    QString problem = m_Stream ? m_Stream->problem() : QString();
    if (!problem.isEmpty()) {
        fail();
        return;
    }
    m_Ended = true;
    remember();
    if (!m_Video) {
        if (m_Repeat == 2) {
            start(0);
            return;
        }
        int to = following(1);
        if (to >= 0) {
            m_Index = to;
            start(-1);
            return;
        }
    }
    m_Wanted = false;
    m_Waiting = false;
    m_Awake.set(false);
    emit stateChanged();
    emit positionChanged();
}

void FilePlayer::seek(double position)
{
    if (!m_Player || !m_Loaded) {
        return;
    }
    double to = qBound(0.0, position, qMax(0.0, duration() - 200));
    if (m_Ended) {
        start(to);
        return;
    }
    m_Player->setPosition(qint64(to));
    m_StillTicks = 0;
    emit positionChanged();
    showSubtitle();
}

void FilePlayer::tick()
{
    if (!m_Player) {
        return;
    }
    double at = position();
    bool moved = at != m_Shown;
    m_StillTicks = moved || !m_Wanted ? 0 : m_StillTicks + 1;
    if (moved) {
        m_Shown = at;
        emit positionChanged();
        showSubtitle();
    }

    if (m_Loaded && m_Wanted && !m_Ended) {
        if (!m_Held && m_StillTicks > 7 && m_Stream && m_Stream->waiting()) {
            m_Held = true;
            m_Player->pause();
        }
        else if (m_Held && m_Stream && m_Stream->ready()) {
            m_Held = false;
            m_StillTicks = 0;
            m_Player->play();
        }
    }
    QString broken = m_Stream ? m_Stream->problem() : QString();
    if (!broken.isEmpty() && (m_Held || !m_Loaded)) {
        fail();
        return;
    }

    bool waiting = !m_Ended && (!m_Loaded || m_Held || (m_Wanted && m_StillTicks > 3));
    if (waiting != m_Waiting) {
        m_Waiting = waiting;
        emit stateChanged();
    }
    if (++m_RememberedAt % 50 == 0 && m_Wanted) {
        remember();
    }
}

#else

bool FilePlayer::hasPicture() const { return false; }
double FilePlayer::position() const { return 0; }
double FilePlayer::duration() const { return 0; }
QStringList FilePlayer::soundTracks() const { return {}; }
int FilePlayer::soundTrack() const { return -1; }
void FilePlayer::setSoundTrack(int) {}
QStringList FilePlayer::subtitleTracks() const { return {}; }
void FilePlayer::setRate(double) {}
void FilePlayer::applySound() {}
void FilePlayer::setPicture(QObject *) {}
void FilePlayer::dropPicture(QObject *) {}
void FilePlayer::release() {}
void FilePlayer::start(double) {}
void FilePlayer::loaded() {}
void FilePlayer::reachedEnd() {}
void FilePlayer::seek(double) {}
void FilePlayer::tick() {}

#endif

FileCoverProvider::FileCoverProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

QImage FileCoverProvider::requestImage(const QString &, QSize *size, const QSize &wanted)
{
    QImage image = Files::get()->player()->coverImage();
    if (size) {
        *size = image.size();
    }
    if (image.isNull()) {
        return image;
    }
    int side = qMin(image.width(), image.height());
    image = image.copy((image.width() - side) / 2, (image.height() - side) / 2, side, side);
    if (wanted.isValid() && side > wanted.width()) {
        image = image.scaled(wanted, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return FileThumbs::rounded(image);
}
