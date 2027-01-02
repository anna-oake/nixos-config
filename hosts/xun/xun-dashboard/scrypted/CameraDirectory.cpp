#include "CameraDirectory.h"
#include "../DashboardSettings.h"
#include <QJsonDocument>
#include <QNetworkReply>
#include <QUrlQuery>
#include <utility>

namespace {
QString proxyId(const QJsonObject &obj) { return obj.value("__remote_proxy_id").toString(); }

QJsonObject localProxy(const QString &name, const QString &type)
{
    return {{"__remote_proxy_id", name}, {"__remote_constructor_name", type}};
}

QUrl playbackUrl(const QJsonObject &descriptor, const QString &host)
{
    auto routes = descriptor.value("urls").toArray();
    routes.append(descriptor.value("url"));
    for (const auto &route : routes) {
        QUrl url(route.toString());
        if (!url.isValid() || url.host().isEmpty() || (url.scheme() != "rtsp" && url.scheme() != "rtsps"))
            continue;
        if (url.host() == "localhost" || url.host() == "127.0.0.1" || url.host() == "::1")
            url.setHost(host);
        return url;
    }
    return {};
}
}

CameraDirectory::CameraDirectory()
{
    retry.setSingleShot(true);
    watchdog.setSingleShot(true);
    connect(&retry, &QTimer::timeout, this, &CameraDirectory::login);
    connect(&watchdog, &QTimer::timeout, this, &CameraDirectory::reconnect);
    connect(&socket, &QWebSocket::disconnected, this, &CameraDirectory::reconnect);
    connect(&socket, &QWebSocket::errorOccurred, this, &CameraDirectory::reconnect);
    connect(&socket, &QWebSocket::textMessageReceived, this, &CameraDirectory::receive);
    QTimer::singleShot(0, this, &CameraDirectory::login);
}

void CameraDirectory::setStatus(const QString &value)
{
    if (message == value) return;
    message = value;
    emit statusChanged();
}

void CameraDirectory::login()
{
    const auto &settings = DashboardSettings::current();
    const auto config = settings.integrations.value("scrypted").toMap();
    host = QUrl(config.value("host").toString());
    if (!settings.integrationError.isEmpty() || host.scheme() != "https" || host.host().isEmpty()
            || !host.userInfo().isEmpty() || config.value("token").toString().isEmpty()) {
        setStatus(settings.integrationError.isEmpty() ? tr("Check Scrypted settings") : settings.integrationError);
        return;
    }
    setStatus(tr("Finding cameras…"));
    QNetworkRequest request(host.resolved(QUrl("/login")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(12000);
    const QJsonObject credentials{{"username", config.value("username").toString()},
                                  {"password", config.value("token").toString()}};
    auto *reply = network.post(request, QJsonDocument(credentials).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const auto auth = QJsonDocument::fromJson(reply->readAll()).object().value("authorization").toString();
        if (reply->error() != QNetworkReply::NoError || auth.isEmpty()) {
            reconnect();
            return;
        }
        auto endpoint = host.resolved(QUrl("/endpoint/@scrypted/core/engine.io/api/"));
        endpoint.setScheme("wss");
        endpoint.setQuery(QStringLiteral("EIO=4&transport=websocket"));
        QNetworkRequest upgrade(endpoint);
        upgrade.setRawHeader("Authorization", auth.toUtf8());
        watchdog.start(15000);
        socket.open(upgrade);
    });
}

void CameraDirectory::reconnect()
{
    if (retry.isActive()) return;
    retry.start(3000);
    watchdog.stop();
    stateReceived = false;
    api.clear();
    mediaManager.clear();
    socket.abort();
    const auto abandoned = std::exchange(pending, {});
    for (const auto &callback : abandoned) callback({});
    setStatus(tr("Scrypted disconnected · reconnecting"));
}

void CameraDirectory::send(const QJsonObject &object)
{
    socket.sendTextMessage("4" + QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)));
}

void CameraDirectory::receive(const QString &packet)
{
    if (packet.isEmpty()) return;
    switch (packet.front().unicode()) {
    case '0': { // Engine.IO open
        auto hello = QJsonDocument::fromJson(packet.mid(1).toUtf8()).object();
        heartbeatMs = qBound(5000, hello.value("pingInterval").toInt(25000)
                                  + hello.value("pingTimeout").toInt(20000), 120000);
        break;
    }
    case '1': reconnect(); return;
    case '2': socket.sendTextMessage("3" + packet.mid(1)); break;
    case '4': {
        const auto request = QJsonDocument::fromJson(packet.mid(1).toUtf8()).object();
        const auto type = request.value("type").toString();
        if (type == "result") {
            auto callback = pending.take(request.value("id").toString());
            if (callback) callback(request.value("throw").toBool() ? QJsonObject{} : request.value("result").toObject());
        } else if (type == "apply" || type == "param") {
            receiveCall(request);
        }
        break;
    }
    }
    watchdog.start(ready() ? heartbeatMs : 15000);
}

void CameraDirectory::receiveCall(const QJsonObject &request)
{
    QJsonValue result(QJsonValue::Null);
    const auto args = request.value("args").toArray();
    const auto target = request.value("proxyId").toString();
    const auto method = request.value("method").toString();
    if (request.value("param") == "getRemote") {
        result = localProxy("getRemote", "Function");
    } else if (target == "getRemote" && !args.isEmpty()) {
        api = proxyId(args.at(0).toObject());
        auto remote = localProxy("dashboard", "Object");
        remote.insert("__remote_proxy_oneway_methods", QJsonArray{"setSystemState","notify","updateDeviceState","setNativeId","ioEvent"});
        result = remote;
    } else if (target == "dashboard") {
        if (method == "setSystemState" && !args.isEmpty()) {
            states = args.at(0).toObject();
            stateReceived = true;
            apply(api, "getMediaManager", {}, [this](const QJsonObject &proxy) {
                mediaManager = proxyId(proxy);
                if (!ready()) { reconnect(); return; }
                publish();
                emit connected();
            });
        } else if (method == "updateDeviceState" && args.size() >= 2) {
            const auto id = args.at(0).toString();
            if (args.at(1).isObject()) states.insert(id, args.at(1));
            else states.remove(id);
            if (ready()) publish();
        } else if (method == "notify" && args.size() >= 3) {
            const auto event = args.at(1).toObject();
            const auto key = event.value("property").toString();
            if ((key == "name" || key == "interfaces") && event.value("mixinId").toString().isEmpty()) {
                const auto id = args.at(0).toString();
                auto state = states.value(id).toObject();
                state.insert(key, args.at(2));
                states.insert(id, state);
                if (ready()) publish();
            }
        }
    }
    if (!request.value("oneway").toBool() && request.value("id").isString())
        send({{"type","result"}, {"id",request.value("id")}, {"result",result}});
}

void CameraDirectory::publish()
{
    QVariantMap next;
    for (auto it = states.begin(); it != states.end(); ++it) {
        const auto state = it.value().toObject();
        if (state.value("interfaces").toObject().value("value").toArray().contains("VideoCamera"))
            next.insert(it.key(), state.value("name").toObject().value("value").toString(it.key()));
    }
    if (next != names) { names = next; emit camerasChanged(); }
    setStatus(names.isEmpty() ? tr("No cameras visible to this account") : QString{});
}

void CameraDirectory::apply(const QString &proxy, const QString &method, const QJsonArray &args, Result callback)
{
    if (proxy.isEmpty()) { callback({}); return; }
    const auto id = QString::number(++sequence);
    pending.insert(id, std::move(callback));
    send({{"type","apply"}, {"id",id}, {"proxyId",proxy}, {"method",method}, {"args",args}});
    QTimer::singleShot(15000, this, [this,id] {
        auto callback = pending.take(id);
        if (callback) callback({});
    });
}

void CameraDirectory::release(const QJsonObject &proxy)
{
    if (proxyId(proxy).isEmpty()) return;
    send({{"type","finalize"}, {"__local_proxy_id",proxyId(proxy)},
          {"__local_proxy_finalizer_id",proxy.value("__remote_proxy_finalizer_id")}});
}

void CameraDirectory::requestStream(const QString &id, bool preview, Result done)
{
    if (!ready() || !names.contains(id)) { done({}); return; }
    apply(api, "getDeviceById", {id}, [this,preview,done](const QJsonObject &device) {
        const QJsonObject options{{"destination",preview ? "low-resolution" : "local"},
                                  {"route","direct"}, {"prebuffer",0}};
        apply(proxyId(device), "getVideoStream", {options}, [this,device,done](const QJsonObject &media) {
            release(device);
            if (proxyId(media).isEmpty()) { done({}); return; }
            const QJsonObject ref{{"__local_proxy_id",proxyId(media)}};
            apply(mediaManager, "convertMediaObjectToJSON", {ref,"x-scrypted/x-ffmpeg-input"},
                  [this,media,done](const QJsonObject &descriptor) {
                release(media);
                const auto url = playbackUrl(descriptor, host.host());
                if (url.isEmpty()) { done({}); return; }
                const auto tracks = descriptor.value("mediaStreamOptions").toObject();
                done({{"stream",url.toString(QUrl::FullyEncoded)}, {"hasAudio",tracks.value("audio").isObject()},
                      {"videoCodec",tracks.value("video").toObject().value("codec").toString("h264")}});
            });
        });
    });
}
