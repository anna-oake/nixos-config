#include "DashboardSettings.h"
#include "CameraDirectory.h"
#include <QJsonDocument>
#include <QFileInfo>
#include <QTextStream>
#include "PeripheralTests.h"
#include <QPlaybackOptions>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

int main(int argc, char **argv)
{
#ifdef Q_OS_LINUX
    // GLib's default context belongs exclusively to the acquisition thread.
    qputenv("QT_NO_GLIB", "1");
#endif
    if (QFileInfo(QString::fromLocal8Bit(argv[0])).fileName() == "xun-scrypted-cameras"
            || (argc > 1 && QByteArray(argv[1]) == "--list-cameras")) {
        QCoreApplication cli(argc, argv);
        const auto args = cli.arguments();
        CameraDirectory directory;
        QObject::connect(&directory, &CameraDirectory::connected, &cli, [&] {
            if (args.contains("--open")) {
                const auto id = args.value(args.indexOf("--open") + 1);
                directory.requestStream(id, args.contains("--preview"), [&](const QJsonObject &result) {
                    if (!result.isEmpty())
                        QTextStream(stdout) << QJsonDocument(result).toJson(QJsonDocument::Compact) << Qt::endl;
                    cli.exit(result.isEmpty() ? 1 : 0);
                });
            } else {
                QJsonArray rows;
                const auto cameras = directory.cameras();
                for (auto it = cameras.begin(); it != cameras.end(); ++it)
                    rows.append(QJsonObject{{"id", it.key()}, {"name", it.value().toString()}});
                QTextStream(stdout) << QJsonDocument(rows).toJson(QJsonDocument::Compact) << Qt::endl;
                cli.quit();
            }
        });
        QTimer::singleShot(30000, &cli, [&] {
            QTextStream(stderr) << (directory.status().isEmpty() ? "Camera request timed out" : directory.status()) << Qt::endl;
            cli.exit(1);
        });
        return cli.exec();
    }
    QGuiApplication app(argc, argv);
#ifdef Q_OS_LINUX
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
#endif
    QFontDatabase::addApplicationFont(QStringLiteral(DASHBOARD_DATA_DIR "/DepartureMono.otf"));
    QFontDatabase::addApplicationFont(QStringLiteral(DASHBOARD_DATA_DIR "/Display.ttf"));

    QQmlApplicationEngine engine;
    auto *tests = engine.singletonInstance<PeripheralTests *>("Xun", "PeripheralTests");
    if (!tests)
        return 1;
    tests->installFrameProvider(engine);
    app.installEventFilter(tests);
    QPlaybackOptions liveOptions;
    liveOptions.setPlaybackIntent(QPlaybackOptions::PlaybackIntent::LowLatencyStreaming);
    liveOptions.setProbeSize(32 * 1024);
    liveOptions.setNetworkTimeout(std::chrono::seconds(5));
    const auto &settings = DashboardSettings::current();
    engine.setInitialProperties({{"livePlaybackOptions", QVariant::fromValue(liveOptions)},
                                 {"cardRows", settings.rows}, {"settingsError", settings.error}});
    engine.loadFromModule("Xun", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    tests->start();
    int status = app.exec();
    // Stop acquisitions before the engine releases the preview provider.
    tests->stop();
    return status;
}
