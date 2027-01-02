#include "CameraSession.h"
#include "CameraDirectory.h"
#include <QPointer>
#include <QQmlEngine>
#ifdef Q_OS_LINUX
#include "LinuxPlayback.h"
#endif
#include <QVideoFrame>

CameraSession::CameraSession()
{
#ifdef Q_OS_LINUX
    playback = new LinuxPlayback(this);
    playback->failed = [this] { emit failed(); };
#endif
}
void CameraSession::attach(QVideoSink *sink)
{
#ifdef Q_OS_LINUX
    playback->sink = sink;
#else
    Q_UNUSED(sink);
#endif
}
void CameraSession::setMuted(bool muted)
{
#ifdef Q_OS_LINUX
    playback->setMuted(muted);
#else
    Q_UNUSED(muted);
#endif
}
CameraSession::~CameraSession()
{
    release();
}

void CameraSession::release()
{
    ++generation;
#ifdef Q_OS_LINUX
    playback->stop();
#endif
    pending = false;
}

void CameraSession::setStream(const QJsonObject &result)
{
    const QUrl url(result.value("stream").toString());
    if (url.host().isEmpty()) {
        emit failed();
        return;
    }
    const bool hasAudio = result.value("hasAudio").toBool();
#ifdef Q_OS_LINUX
    if (!playback->start(url, result.value("videoCodec").toString(), hasAudio)) {
        emit failed();
        return;
    }
    emit opened({}, hasAudio);
#else
    emit opened(url, hasAudio);
#endif
}

qint64 CameraSession::frameTime(QVideoSink *sink) const
{
    return sink ? sink->videoFrame().startTime() : -1;
}

void CameraSession::open(const QString &id, bool preview)
{
    if (pending) return;
    auto *directory = qmlEngine(this)->singletonInstance<CameraDirectory *>("Xun", "CameraDirectory");
    if (!directory) { emit failed(); return; }
    pending = true;
    const auto request = ++generation;
    directory->requestStream(id, preview, [self = QPointer(this), request](const QJsonObject &result) {
        if (!self || self->generation != request) return;
        self->pending = false;
        self->setStream(result);
    });
}
