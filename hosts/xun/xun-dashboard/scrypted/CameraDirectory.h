#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QVariantMap>
#include <QWebSocket>
#include <QtQml/qqmlregistration.h>
#include <functional>

class CameraDirectory : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap cameras READ cameras NOTIFY camerasChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
public:
    using Result = std::function<void(QJsonObject)>;
    CameraDirectory();
    QVariantMap cameras() const { return names; }
    QString status() const { return message; }
    bool ready() const { return stateReceived && !mediaManager.isEmpty(); }
    void requestStream(const QString &id, bool preview, Result result);
signals:
    void camerasChanged();
    void statusChanged();
    void connected();
private:
    void login();
    void reconnect();
    void receive(const QString &packet);
    void receiveCall(const QJsonObject &request);
    void publish();
    void send(const QJsonObject &message);
    void apply(const QString &proxy, const QString &method, const QJsonArray &args, Result callback);
    void release(const QJsonObject &proxy);
    void setStatus(const QString &status);
    QNetworkAccessManager network;
    QWebSocket socket;
    QTimer watchdog, retry;
    QUrl host;
    QVariantMap names;
    QJsonObject states;
    QString api, mediaManager, message;
    bool stateReceived = false;
    quint64 sequence = 0;
    int heartbeatMs = 30000;
    QHash<QString, Result> pending;
};
