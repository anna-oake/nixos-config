#include "PeripheralTests.h"

static const QString unavailable = QStringLiteral("Available on Xun");

void PeripheralTests::installFrameProvider(QQmlEngine &) {}
void PeripheralTests::start()
{
    for (auto field : {"camera", "motion", "light", "lid", "ble", "brightness", "jack", "audio0", "audio1"})
        publish(field, unavailable);
    publish("hardwareAvailable", false);
    publish("volumeEnabled", false);
    publish("motionButtonEnabled", false);
}
void PeripheralTests::stop() {}
void PeripheralTests::setVolume(int) {}
void PeripheralTests::testAudio(int, int) {}
void PeripheralTests::setBrightness(int) {}
void PeripheralTests::requestPower(bool) { emit powerRequestFinished(unavailable); }
void PeripheralTests::refresh() {}
void PeripheralTests::toggleLight() {}
void PeripheralTests::toggleCover() {}
void PeripheralTests::toggleMotion() {}
void PeripheralTests::toggleScan() {}
void PeripheralTests::startCamera(bool) {}
void PeripheralTests::stopCamera() {}
void PeripheralTests::stopCover() {}
void PeripheralTests::stopScan() {}
void PeripheralTests::stopSensors() {}
