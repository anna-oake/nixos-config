#include "hardware.h"
#include "PeripheralTests.h"
#include <glib.h>

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QGuiApplication>
#include <QInputDevice>
#include <QKeyEvent>
#include <QMutex>
#include <QQmlApplicationEngine>
#include <QQmlPropertyMap>
#include <QQuickImageProvider>

class Frames final : public QQuickImageProvider
{
public:
    Frames() : QQuickImageProvider(Image) {}
    QImage requestImage(const QString &, QSize *size, const QSize &) override
    {
        QMutexLocker lock(&mutex);
        if (size)
            *size = latest.size();
        return latest;
    }
    QMutex mutex;
    QImage latest;
    bool notificationPending = false;
};

static PeripheralTests *panel;
PeripheralTests::PeripheralTests()
{
    panel = this;
    // Register keys before QML installs bindings so even offline devices
    // have a notify signal from the first evaluation.
    for (const char *key : {"volumeEnabled",
                            "motionButtonEnabled",
                            "coverButtonEnabled",
                            "stopCameraEnabled",
                            "devices",
                            "axes",
                            "preview",
                            "camera",
                            "light",
                            "motion",
                            "cover",
                            "ble",
                            "key",
                            "lid",
                            "brightness",
                            "battery",
                            "network",
                            "adapter",
                            "audio0",
                            "audio1",
                            "jack",
                            "lightButton",
                            "motionButton",
                            "coverButton",
                            "bleButton"})
        state->insert(key, QVariant());
    for (auto prefix : {"left", "right", "record", "play"})
        for (int i = 0; i < 2; ++i)
            state->insert(QString("%1%2Enabled").arg(prefix).arg(i), false);
    state->freeze();
}
void PeripheralTests::installFrameProvider(QQmlEngine &engine)
{
    frames = new Frames;
    engine.addImageProvider("camera", frames);
}

void PeripheralTests::publish(const QString &key, const QVariant &value)
{
    if (state->value(key) != value)
        state->insert(key, value);
}
void PeripheralTests::armKeys()
{
    keysArmed = true;
    publish("key", "Waiting for a key…");
}

bool PeripheralTests::hasTouch() const
{
    for (auto *device : QInputDevice::devices())
        if (device->type() == QInputDevice::DeviceType::TouchScreen)
            return true;
    return false;
}

bool PeripheralTests::eventFilter(QObject *, QEvent *event)
{
    if (keysArmed && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        auto name = key->keyCombination().key();
        QString label = QKeySequence(name).toString(QKeySequence::NativeText);
        publish("key",
                QString("%1  /  %2").arg(label.isEmpty() ? "Unknown key" : label).arg(key->nativeScanCode()));
    }
    return false;
}

// Attach to the worker's GLib context even if the request arrives during
// device initialization. Commands and their hardware callbacks are serialized.
template <class F> void enqueue(F fn)
{
    g_idle_add_full(
        G_PRIORITY_DEFAULT,
        [](gpointer data) -> gboolean {
            (*static_cast<F *>(data))();
            return G_SOURCE_REMOVE;
        },
        new F(std::move(fn)), [](gpointer data) { delete static_cast<F *>(data); });
}

void PeripheralTests::start() { worker = std::thread(hardware_run); }
void PeripheralTests::stop()
{
    if (worker.joinable()) {
        enqueue(hardware_stop);
        worker.join();
    }
}

void PeripheralTests::setVolume(int volume)
{
    enqueue([=] { audio_set_volume(volume); });
}
void PeripheralTests::testAudio(int route, int action)
{
    enqueue([=] { audio_test(route, action); });
}
void PeripheralTests::setBrightness(int level)
{
    enqueue([=] { set_brightness(level); });
}
void PeripheralTests::requestPower(bool reboot)
{
    auto message = QDBusMessage::createMethodCall("org.freedesktop.login1", "/org/freedesktop/login1",
                                                  "org.freedesktop.login1.Manager", reboot ? "Reboot" : "PowerOff");
    message << false; // The kiosk session has no interactive authentication agent.
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
        QDBusPendingReply<> reply = *watcher;
        emit powerRequestFinished(reply.isError() ? reply.error().message() : QString());
        watcher->deleteLater();
    });
}

void PeripheralTests::refresh()
{
    enqueue([=] { update_status(); });
}
void PeripheralTests::toggleLight()
{
    enqueue([=] { light_toggle(); });
}
void PeripheralTests::toggleCover()
{
    enqueue([=] { cover_toggle(); });
}
void PeripheralTests::toggleMotion()
{
    enqueue([=] { motion_toggle(); });
}
void PeripheralTests::toggleScan()
{
    enqueue([=] { ble_toggle(); });
}
void PeripheralTests::startCamera(bool rear)
{
    enqueue([=] { camera_start(rear); });
}
void PeripheralTests::stopCamera()
{
    enqueue([=] { camera_end(); });
}
void PeripheralTests::stopCover()
{
    enqueue([=] { cover_end(); });
}
void PeripheralTests::stopScan()
{
    enqueue([=] { ble_end(); });
}
void PeripheralTests::stopSensors()
{
    enqueue([=] {
        camera_end();
        light_end();
        motion_end();
    });
}

// Queued deliveries are owned by the UI thread. Only the newest camera image
// is retained when the compositor can't present at the acquisition rate.
template <typename F> static void deliver(F fn)
{
    QMetaObject::invokeMethod(panel, std::move(fn), Qt::QueuedConnection);
}
void report_text(const char *field, const char *value)
{
    deliver([key = QString::fromUtf8(field), text = QString::fromUtf8(value)] { panel->publish(key, text); });
}
void report_enabled(const char *field, int enabled)
{
    deliver([key = QString::fromUtf8(field) + "Enabled", enabled] { panel->publish(key, bool(enabled)); });
}
void report_device(const char *path, const char *description)
{
    deliver([id = QString::fromUtf8(path), text = QString::fromUtf8(description)] {
        if (id.isEmpty())
            panel->devices.clear();
        else
            panel->devices.insert(id, text);
        panel->publish("devices", QStringList(panel->devices.values()));
    });
}
void report_frame(const unsigned char *rgba, int width, int height, int stride)
{
    auto *frames = panel->frames;
    QImage image;
    if (rgba)
        image = QImage(rgba, width, height, stride, QImage::Format_RGBA8888).copy();
    QMutexLocker lock(&frames->mutex);
    frames->latest = std::move(image);
    if (frames->notificationPending)
        return;
    frames->notificationPending = true;
    deliver([frames] {
        QMutexLocker guard(&frames->mutex);
        bool clear = frames->latest.isNull();
        frames->notificationPending = false;
        guard.unlock();
        panel->publish("preview", clear ? QString() : QString("image://camera/%1").arg(++panel->frameNumber));
    });
}
void report_sample(long long timestamp, float x, float y, float z)
{
    deliver([=] {
        auto &samples = panel->samples;
        if (!timestamp)
            samples.clear();
        else {
            while (!samples.empty() && (timestamp - samples.front().time > PeripheralTests::historyMicros ||
                                        samples.size() >= PeripheralTests::sampleLimit))
                samples.pop_front();
            samples.push_back({timestamp, {x, y, z}});
        }
        panel->publish("axes", timestamp ? QVariantList{x, y, z} : QVariantList{});
        emit panel->samplesChanged();
    });
}
