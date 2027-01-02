#pragma once
#include <QVariantList>
#include <QVariantMap>
#include <QString>

struct DashboardSettings {
    QVariantList rows;
    QVariantMap integrations;
    QString error;
    QString integrationError;
    static const DashboardSettings &current();
};
