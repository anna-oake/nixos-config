#pragma once
#include <QObject>
#include <QMutex>
#include <QPointer>
#include <QVideoSink>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <functional>
#include <memory>
#include <utility>
#include <gst/app/gstappsink.h>

// The streaming thread copies at most one pending frame into Qt-owned memory.
class LinuxPlayback final : public QObject {
public:
    explicit LinuxPlayback(QObject *parent);
    ~LinuxPlayback() override;
    bool start(const QUrl &url, const QString &codec, bool audio);
    void stop();
    void setMuted(bool muted);
    QPointer<QVideoSink> sink;
    std::function<void()> failed;
private:
    GstFlowReturn receive(GstAppSink *source);
    GstElement *pipeline = nullptr;
    GstElement *volume = nullptr;
    bool muted = true;
    QMutex mutex;
    QVideoFrame pending;
    bool posted = false;
};
