#include "DashboardSettings.h"
#include <QDir>
#include <QFile>
#include <QSet>
#include <QRegularExpression>
#include <yaml-cpp/yaml.h>
#include <stdexcept>

namespace {
QString configDirectory()
{
    return qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config") + "/xun-dashboard";
}

QString settingsPath()
{
    if (qEnvironmentVariableIsSet("XUN_DASHBOARD_SETTINGS"))
        return qEnvironmentVariable("XUN_DASHBOARD_SETTINGS");
    const auto userFile = configDirectory() + "/settings.yaml";
    if (QFile::exists(userFile))
        return userFile;
    const QString systemFile = "/etc/xun-dashboard/settings.yaml";
    return QFile::exists(systemFile) ? systemFile : QStringLiteral(DASHBOARD_DATA_DIR "/settings.yaml");
}

QString interpolate(const QString &input)
{
    static const QRegularExpression variable(R"(\$\{([A-Za-z_][A-Za-z_0-9]*)\})");
    QString output;
    qsizetype start = 0;
    for (const auto &match : variable.globalMatch(input)) {
        const auto key = match.captured(1);
        output += input.sliced(start, match.capturedStart() - start);
        if (qEnvironmentVariableIsSet(key.toLatin1().constData())) {
            output += qEnvironmentVariable(key.toLatin1().constData());
        } else {
            const auto directory = qEnvironmentVariable("CREDENTIALS_DIRECTORY", configDirectory() + "/credentials");
            QFile secret(directory + "/" + key);
            if (!secret.open(QIODevice::ReadOnly))
                throw std::runtime_error(("Missing settings variable " + key).toStdString());
            auto bytes = secret.readAll();
            while (bytes.endsWith('\n') || bytes.endsWith('\r'))
                bytes.chop(1);
            output += QString::fromUtf8(bytes);
        }
        start = match.capturedEnd();
    }
    return output + input.sliced(start);
}

QVariant readValue(const YAML::Node &node, int depth = 0)
{
    if (depth > 32)
        throw std::runtime_error("Dashboard settings are nested too deeply");
    if (node.IsMap()) {
        QVariantMap map;
        for (const auto &entry : node) {
            if (!entry.first.IsScalar())
                throw std::runtime_error("Settings keys must be strings");
            const auto key = QString::fromStdString(entry.first.Scalar());
            if (map.contains(key))
                throw std::runtime_error("Duplicate settings key");
            map.insert(key, readValue(entry.second, depth + 1));
        }
        return map;
    }
    if (node.IsSequence()) {
        QVariantList items;
        for (const auto &entry : node)
            items.append(readValue(entry, depth + 1));
        return items;
    }
    if (!node.IsScalar())
        return {};
    const auto text = QString::fromStdString(node.Scalar());
    if (node.Tag() == "?") {
        if (text == "true" || text == "false")
            return text == "true";
        bool ok;
        auto number = text.toLongLong(&ok);
        if (ok) return number;
        auto decimal = text.toDouble(&ok);
        if (ok) return decimal;
    }
    return interpolate(text);
}

DashboardSettings load()
{
    DashboardSettings settings;
    try {
        QFile file(settingsPath());
        if (!file.open(QIODevice::ReadOnly))
            throw std::runtime_error("Cannot open dashboard settings");
        const auto root = YAML::Load(file.readAll().toStdString());
        if (!root["layout"].IsSequence())
            throw std::runtime_error("Dashboard layout must be a list of rows");
        for (const auto &row : root["layout"]) {
            if (!row.IsSequence() || !row.size())
                throw std::runtime_error("Each dashboard row must contain cards");
            for (const auto &card : row) {
                if (!card.IsMap() || !card["type"].IsScalar() || !card["settings"].IsMap())
                    throw std::runtime_error("Every card needs a type and settings map");
                if (card["type"].Scalar() == "camera-strip") {
                    const auto options = card["settings"];
                    if (!options["cameraIds"].IsSequence())
                        throw std::runtime_error("Camera Strip needs a list of camera IDs");
                    QSet<QString> ids;
                    for (const auto &id : options["cameraIds"]) {
                        const auto value = readValue(id);
                        if (value.metaType().id() != QMetaType::QString || value.toString().isEmpty()
                                || ids.contains(value.toString()))
                            throw std::runtime_error("Camera Strip IDs must be unique, quoted strings");
                        ids.insert(value.toString());
                    }
                    if (options["previewHeight"] && options["previewHeight"].as<int>() <= 0)
                        throw std::runtime_error("Camera Strip previewHeight must be positive");
                }
            }
        }
        settings.rows = readValue(root["layout"]).toList();
        if (root["integrations"]) {
            try {
                settings.integrations = readValue(root["integrations"]).toMap();
            } catch (const std::runtime_error &error) {
                settings.integrationError = QString::fromUtf8(error.what());
            }
        }
    } catch (const YAML::Exception &error) {
        settings.error = QStringLiteral("Invalid dashboard YAML at line %1").arg(error.mark.line + 1);
    } catch (const std::runtime_error &error) {
        settings.error = QString::fromUtf8(error.what());
    }
    return settings;
}
}

const DashboardSettings &DashboardSettings::current()
{
    static const auto settings = load();
    return settings;
}
