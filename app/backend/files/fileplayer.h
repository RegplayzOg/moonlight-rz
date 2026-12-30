#pragma once

#include "screenawake.h"
#include "subtitles.h"

#include <QImage>
#include <QMutex>
#include <QObject>
#include <QQuickImageProvider>
#include <QTimer>
#include <QVariant>

#include <atomic>
#include <memory>

class FileStream;
class QAudioOutput;
class QIODevice;
class QMediaPlayer;
class QVideoSink;

class FilePlayer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool active READ active NOTIFY itemChanged)
    Q_PROPERTY(bool video READ video NOTIFY itemChanged)
    Q_PROPERTY(QString uuid READ uuid NOTIFY itemChanged)
    Q_PROPERTY(QVariantMap item READ item NOTIFY itemChanged)
    Q_PROPERTY(QString name READ name NOTIFY itemChanged)
    Q_PROPERTY(QString title READ title NOTIFY detailsChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY detailsChanged)
    Q_PROPERTY(QString album READ album NOTIFY detailsChanged)
    Q_PROPERTY(QString cover READ cover NOTIFY detailsChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY stateChanged)
    Q_PROPERTY(bool waiting READ waiting NOTIFY stateChanged)
    Q_PROPERTY(bool ended READ ended NOTIFY stateChanged)
    Q_PROPERTY(bool hasPicture READ hasPicture NOTIFY detailsChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY detailsChanged)
    Q_PROPERTY(double volume READ volume WRITE setVolume NOTIFY soundChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY soundChanged)
    Q_PROPERTY(double rate READ rate WRITE setRate NOTIFY soundChanged)
    Q_PROPERTY(QStringList soundTracks READ soundTracks NOTIFY tracksChanged)
    Q_PROPERTY(int soundTrack READ soundTrack WRITE setSoundTrack NOTIFY tracksChanged)
    Q_PROPERTY(QStringList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(int subtitleTrack READ subtitleTrack WRITE setSubtitleTrack NOTIFY tracksChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY subtitleChanged)
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    Q_PROPERTY(int queueIndex READ queueIndex NOTIFY queueChanged)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY queueChanged)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY queueChanged)
    Q_PROPERTY(int repeat READ repeat WRITE setRepeat NOTIFY queueChanged)
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY queueChanged)

public:
    explicit FilePlayer(QObject *parent = nullptr);
    ~FilePlayer() override;

    static bool available();
    static void setSilent(bool silent);

    bool active() const { return m_Index >= 0; }
    bool video() const { return m_Video; }
    QString uuid() const { return m_Uuid; }
    QVariantMap item() const { return m_Queue.value(m_Index).toMap(); }
    QString name() const;
    QString title() const;
    QString artist() const { return m_Artist; }
    QString album() const { return m_Album; }
    QString cover() const;
    bool playing() const { return m_Wanted && m_Problem.isEmpty() && !m_Ended; }
    bool waiting() const { return active() && m_Waiting && m_Problem.isEmpty(); }
    bool ended() const { return m_Ended; }
    bool hasPicture() const;
    QString problem() const { return m_Problem; }
    double position() const;
    double duration() const;
    double volume() const { return m_Volume; }
    void setVolume(double volume);
    bool muted() const { return m_Muted; }
    void setMuted(bool muted);
    double rate() const { return m_Rate; }
    void setRate(double rate);
    QStringList soundTracks() const;
    int soundTrack() const;
    void setSoundTrack(int track);
    QStringList subtitleTracks() const;
    int subtitleTrack() const { return m_SubtitleTrack; }
    void setSubtitleTrack(int track);
    QString subtitle() const { return m_Subtitle; }
    QVariantList queue() const { return m_Queue; }
    int queueIndex() const { return m_Index; }
    bool hasNext() const;
    bool hasPrevious() const;
    int repeat() const { return m_Repeat; }
    void setRepeat(int repeat);
    bool shuffle() const { return m_Shuffle; }
    void setShuffle(bool shuffle);

    int frames() const { return m_Frames.load(); }
    QImage coverImage() const;
    std::shared_ptr<FileStream> stream() const { return m_Stream; }

    Q_INVOKABLE void open(const QString &uuid, const QVariantList &queue, int index, bool video);
    Q_INVOKABLE void playAt(int index);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void close();
    Q_INVOKABLE void seek(double position);
    Q_INVOKABLE void step(double milliseconds);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void retry();
    Q_INVOKABLE void setPicture(QObject *sink);
    Q_INVOKABLE void dropPicture(QObject *sink);

signals:
    void itemChanged();
    void detailsChanged();
    void stateChanged();
    void positionChanged();
    void soundChanged();
    void tracksChanged();
    void subtitleChanged();
    void queueChanged();
    void continued(double position);

private:
    struct Outside
    {
        QString name;
        QString label;
        bool loaded = false;
        QList<SubtitleLine> lines;
    };

    void start(double from);
    void release();
    void tick();
    void loaded();
    void reachedEnd();
    void fail();
    void remember();
    void applySound();
    void lookForSubtitles();
    void readSubtitles(int index);
    void showSubtitle();
    void reshuffle();
    int following(int direction) const;
    int insideSubtitles() const;

    QString m_Uuid;
    QVariantList m_Queue;
    int m_Index = -1;
    QList<int> m_Mixed;
    bool m_Video = false;
    bool m_Wanted = false;
    bool m_Waiting = false;
    bool m_Held = false;
    bool m_Ended = false;
    bool m_Loaded = false;
    double m_StartAt = 0;
    double m_Shown = -1;
    QString m_Problem;
    QString m_Title;
    QString m_Artist;
    QString m_Album;
    mutable QMutex m_CoverLock;
    QImage m_Cover;
    int m_CoverNumber = 0;
    double m_Volume = 1;
    bool m_Muted = false;
    double m_Rate = 1;
    int m_Repeat = 0;
    bool m_Shuffle = false;
    QList<Outside> m_Outside;
    int m_SubtitleTrack = -1;
    Subtitles m_Subtitles;
    QString m_Subtitle;
    QTimer m_Timer;
    qint64 m_RememberedAt = 0;
    int m_StillTicks = 0;
    ScreenAwake m_Awake;
    std::atomic_int m_Frames { 0 };
    std::shared_ptr<FileStream> m_Stream;
    QIODevice *m_Device = nullptr;
    QMediaPlayer *m_Player = nullptr;
    QAudioOutput *m_Audio = nullptr;
    QVideoSink *m_Sink = nullptr;
};

class FileCoverProvider : public QQuickImageProvider
{
public:
    FileCoverProvider();
    QImage requestImage(const QString &id, QSize *size, const QSize &wanted) override;
};
