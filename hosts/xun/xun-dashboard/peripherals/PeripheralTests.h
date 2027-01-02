#pragma once
#include "hardware.h"
#include <QQmlPropertyMap>
#include <thread>
#include <QtQml/qqmlregistration.h>
#include <array>
#include <deque>

class Frames;
class QQmlEngine;

class PeripheralTests : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QQmlPropertyMap *readings READ readings CONSTANT)
public:
    PeripheralTests();
    QQmlPropertyMap *readings() { return state; }
    void installFrameProvider(QQmlEngine &engine);
    void start();
    void stop();
    static constexpr int sampleLimit = 256;
    static constexpr qint64 historyMicros = 10000000;
    struct Sample {
        qint64 time;
        std::array<float, 3> axis;
    };
    const std::deque<Sample> &history() const { return samples; }

    void publish(const QString &key, const QVariant &value);
    Q_INVOKABLE void setVolume(int volume);
    Q_INVOKABLE void testAudio(int route, int action);
    Q_INVOKABLE void setBrightness(int level);
    Q_INVOKABLE void requestPower(bool reboot);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void toggleLight();
    Q_INVOKABLE void toggleCover();
    Q_INVOKABLE void toggleMotion();
    Q_INVOKABLE void toggleScan();
    Q_INVOKABLE void startCamera(bool rear);
    Q_INVOKABLE void stopCamera();
    Q_INVOKABLE void stopCover();
    Q_INVOKABLE void stopScan();
    Q_INVOKABLE void stopSensors();
    Q_INVOKABLE void armKeys();
    Q_INVOKABLE bool hasTouch() const;
    bool eventFilter(QObject *, QEvent *event) override;
signals:
    void samplesChanged();
    void powerRequestFinished(const QString &error);

private:
    friend void report_frame(const unsigned char *, int, int, int);
    friend void report_device(const char *, const char *);
    friend void report_sample(long long, float, float, float);
    std::thread worker;
    Frames *frames = nullptr;
    QQmlPropertyMap *state = QQmlPropertyMap::create(this);
    QMap<QString, QString> devices;
    std::deque<Sample> samples;
    bool keysArmed = false;
    int frameNumber = 0;
};
