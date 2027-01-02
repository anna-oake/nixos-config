#pragma once
#include <QObject>
#include <QJsonObject>
#include <QUrl>
#include <QVideoSink>
#include <QtQml/qqmlregistration.h>

class LinuxPlayback;
class CameraSession : public QObject {
    Q_OBJECT
    QML_ELEMENT
public:
    CameraSession();
    Q_INVOKABLE void attach(QVideoSink *sink);
    Q_INVOKABLE void setMuted(bool muted);
    ~CameraSession() override;
    Q_INVOKABLE void release();
    Q_INVOKABLE qint64 frameTime(QVideoSink *sink) const;
    Q_INVOKABLE void open(const QString &id, bool preview);
signals:
    void opened(const QUrl &url, bool hasAudio);
    void failed();
private:
    void setStream(const QJsonObject &result);
#ifdef Q_OS_LINUX
    LinuxPlayback *playback;
#endif
    bool pending = false;
    quint64 generation = 0;
};
