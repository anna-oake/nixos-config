#include "PeripheralTests.h"
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

int main(int argc, char **argv)
{
    // GLib's default context belongs exclusively to the acquisition thread.
    qputenv("QT_NO_GLIB", "1");
    QGuiApplication app(argc, argv);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
    QFontDatabase::addApplicationFont(QStringLiteral(DASHBOARD_DATA_DIR "/DepartureMono.otf"));
    QFontDatabase::addApplicationFont(QStringLiteral(DASHBOARD_DATA_DIR "/Display.ttf"));

    QQmlApplicationEngine engine;
    auto *tests = engine.singletonInstance<PeripheralTests *>("Xun", "PeripheralTests");
    if (!tests)
        return 1;
    tests->installFrameProvider(engine);
    app.installEventFilter(tests);
    engine.loadFromModule("Xun", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    tests->start();
    int status = app.exec();
    // Stop acquisitions before the engine releases the preview provider.
    tests->stop();
    return status;
}
