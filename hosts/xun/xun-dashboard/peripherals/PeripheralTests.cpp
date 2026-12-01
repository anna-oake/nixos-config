#include "PeripheralTests.h"
#include <QInputDevice>
#include <QKeyEvent>

PeripheralTests::PeripheralTests()
{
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
    state->insert("hardwareAvailable", true);
    state->freeze();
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
