#include "hardware.h"
#include <gio/gio.h>
static GDBusProxy *battery_proxy, *adapter_proxy;

static void brightness_done(GObject *object, GAsyncResult *result, gpointer data)
{
    (void)data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), result, &error);
    report_text("brightness", reply ? "Brightness set." : error->message);
}

void set_brightness(int level)
{
    g_autoptr(GError) error = NULL;
    if (level != 205 && level != 1024 && level != 2047)
        return;
    g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (!bus) {
        report_text("brightness", error->message);
        return;
    }
    report_text("brightness", "Setting brightness…");
    g_dbus_connection_call(bus, "org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
                           "org.freedesktop.login1.Session", "SetBrightness",
                           g_variant_new("(ssu)", "backlight", "5e94000.dsi.0", level),
                           NULL, G_DBUS_CALL_FLAGS_NONE, 3000, NULL,
                           brightness_done, NULL);
}

void update_status(void)
{
    g_autoptr(GVariant) state = battery_proxy ?
        g_dbus_proxy_get_cached_property(battery_proxy, "State") : NULL;
    g_autoptr(GVariant) percentage = battery_proxy ?
        g_dbus_proxy_get_cached_property(battery_proxy, "Percentage") : NULL;
    g_autoptr(GVariant) present = battery_proxy ?
        g_dbus_proxy_get_cached_property(battery_proxy, "IsPresent") : NULL;
    g_autoptr(GVariant) powered = adapter_proxy ?
        g_dbus_proxy_get_cached_property(adapter_proxy, "Powered") : NULL;

    const char *states[] = {
        "unknown", "charging", "discharging", "empty", "full", "pending charge", "pending discharge"
    };
    guint battery_state = state ? g_variant_get_uint32(state) : 0;
    const char *battery_status = battery_state < G_N_ELEMENTS(states) ? states[battery_state] : states[0];
    g_autofree char *battery = percentage && present && g_variant_get_boolean(present) ?
        g_strdup_printf("%.0f%% · %s", g_variant_get_double(percentage), battery_status) :
        g_strdup("unavailable");
    GNetworkConnectivity connection = g_network_monitor_get_connectivity(g_network_monitor_get_default());
    const char *network[] = {
        "unknown", "local", "portal", "limited", "online"
    };
    report_text("battery", battery);
    report_text("network", network[connection]);
    report_text("adapter", powered ? (g_variant_get_boolean(powered) ? "on" : "off") : "unavailable");
}

static void status_changed(GDBusProxy *proxy, GVariant *changed, const char *const *invalidated, gpointer data)
{
    (void)proxy;
    (void)changed;
    (void)invalidated;
    (void)data;
    update_status();
}

static void network_changed(GNetworkMonitor *monitor, GParamSpec *property, gpointer data)
{
    (void)monitor;
    (void)property;
    (void)data;
    update_status();
}

static GDBusProxy *watch_status(const char *name, const char *path, const char *interface)
{
    GDBusProxy *proxy = g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE,
                                                     NULL, name, path, interface, NULL, NULL);
    if (proxy)
        g_signal_connect(proxy, "g-properties-changed", G_CALLBACK(status_changed), NULL);
    return proxy;
}

void system_init(void)
{
    battery_proxy = watch_status("org.freedesktop.UPower", "/org/freedesktop/UPower/devices/DisplayDevice",
                                "org.freedesktop.UPower.Device");
    adapter_proxy = watch_status("org.bluez", "/org/bluez/hci0", "org.bluez.Adapter1");
    g_signal_connect(g_network_monitor_get_default(), "notify::connectivity", G_CALLBACK(network_changed), NULL);
    update_status();
}
