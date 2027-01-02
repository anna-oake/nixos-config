#include "hardware.h"
#include <gio/gio.h>
typedef struct {
    GDBusProxy *proxy;
    guint request;
    gboolean active;
} LightTest;

static LightTest device;

static void light_stop(LightTest *light, const char *status)
{
    if (light->active)
        g_dbus_proxy_call(light->proxy, "ReleaseLight", NULL, G_DBUS_CALL_FLAGS_NONE, 8000, NULL, NULL, NULL);
    light->request++;
    light->active = FALSE;
    report_text("lightButton", "Start light test");
    report_text("light", status);
}

static void light_update(LightTest *light, gboolean changed)
{
    g_autoptr(GVariant) level = g_dbus_proxy_get_cached_property(light->proxy, "LightLevel");
    g_autoptr(GVariant) unit = g_dbus_proxy_get_cached_property(light->proxy, "LightLevelUnit");
    if (!level || !unit)
        return;
    double value = g_variant_get_double(level);
    if (!changed && value == 0)
        return;
    const char *suffix = g_str_equal(g_variant_get_string(unit, NULL), "lux") ? "lx" : "%";
    g_autofree char *text = g_strdup_printf("%.2f %s", value, suffix);
    report_text("light", text);
}

static void light_properties(GDBusProxy *proxy, GVariant *changed, const char *const *invalidated, gpointer data)
{
    (void)proxy;
    (void)invalidated;
    LightTest *light = data;
    g_autoptr(GVariant) level = g_variant_lookup_value(changed, "LightLevel", G_VARIANT_TYPE_DOUBLE);
    if (light->active && level)
        light_update(light, TRUE);
}

typedef struct {
    LightTest *light;
    guint request;
} LightClaim;

static void light_claimed(GObject *source, GAsyncResult *result, gpointer data)
{
    g_autofree LightClaim *claim = data;
    LightTest *light = claim->light;
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_proxy_call_finish(G_DBUS_PROXY(source), result, &error);
    if (!light->active || claim->request != light->request)
        return;
    if (reply)
        light_update(light, FALSE);
    else
        light_stop(light, error->message);
}

void light_toggle(void)
{
    LightTest *light = &device;
    if (light->active) {
        light_stop(light, "Ready.");
        return;
    }
    if (!light->proxy) {
        light->proxy = g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, NULL,
            "net.hadess.SensorProxy", "/net/hadess/SensorProxy", "net.hadess.SensorProxy", NULL, NULL);
        if (light->proxy)
            g_signal_connect(light->proxy, "g-properties-changed", G_CALLBACK(light_properties), light);
    }
    g_autoptr(GVariant) available = light->proxy ?
        g_dbus_proxy_get_cached_property(light->proxy, "HasAmbientLight") : NULL;
    if (!available || !g_variant_get_boolean(available)) {
        report_text("light", "No ambient light sensor reported by the system.");
        return;
    }
    light->active = TRUE;
    report_text("lightButton", "Stop light test");
    report_text("light", "Waiting for a light reading…");
    LightClaim *claim = g_new(LightClaim, 1);
    *claim = (LightClaim){ light, ++light->request };
    g_dbus_proxy_call(light->proxy, "ClaimLight", NULL, G_DBUS_CALL_FLAGS_NONE, 8000,
        NULL, light_claimed, claim);
}

void light_end(void)
{
    light_stop(&device, "Ready.");
}
