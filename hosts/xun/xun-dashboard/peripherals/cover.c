#include "hardware.h"
#include <glib/gstdio.h>
#include <gio/gio.h>
#include <gio/gunixfdlist.h>

typedef struct {
    GDBusProxy *proxy;
    int inhibitor;
    gboolean pending;
    gboolean requested;
} CoverTest;

static CoverTest device;

static void cover_stop(CoverTest *cover)
{
    cover->requested = FALSE;
    g_clear_fd(&cover->inhibitor, NULL);
    report_text("coverButton", "Start cover test");
    report_text("cover", "Start the test to keep the tablet awake when you close the cover.");
}

static void cover_update(CoverTest *cover)
{
    g_autoptr(GVariant) closed = cover->proxy ?
        g_dbus_proxy_get_cached_property(cover->proxy, "LidClosed") : NULL;
    report_text("lid", closed ?
        (g_variant_get_boolean(closed) ? "Cover closed" : "Cover open") : "Cover state unavailable");
    report_enabled("coverButton", closed && !cover->pending);
}

static void cover_properties(GDBusProxy *proxy, GVariant *changed, const char *const *invalidated, gpointer data)
{
    (void)proxy;
    (void)changed;
    (void)invalidated;
    cover_update(data);
}

static void cover_service_changed(GDBusProxy *proxy, GParamSpec *property, gpointer data)
{
    (void)property;
    CoverTest *cover = data;
    g_autofree char *owner = g_dbus_proxy_get_name_owner(proxy);
    if (!owner)
        cover_stop(cover);
    cover_update(cover);
}

static void cover_inhibited(GObject *source, GAsyncResult *result, gpointer data)
{
    CoverTest *cover = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GUnixFDList) fds = NULL;
    g_autoptr(GVariant) reply = g_dbus_proxy_call_with_unix_fd_list_finish(
        G_DBUS_PROXY(source), &fds, result, &error);
    cover->pending = FALSE;

    if (cover->requested) {
        if (reply && fds) {
            int handle;
            g_variant_get(reply, "(h)", &handle);
            cover->inhibitor = g_unix_fd_list_get(fds, handle, &error);
        }
        if (cover->inhibitor >= 0) {
            report_text("coverButton", "Stop cover test");
            report_text("cover", "Suspend on cover close is paused.");
        } else {
            cover_stop(cover);
            report_text("cover", error ? error->message : "Could not pause suspend on cover close.");
        }
    }
    cover_update(cover);
}

void cover_toggle(void)
{
    CoverTest *cover = &device;
    if (!cover->proxy || cover->pending)
        return;
    if (cover->requested) {
        cover_stop(cover);
        return;
    }
    cover->requested = cover->pending = TRUE;
    report_text("cover", "Pausing suspend on cover close…");
    cover_update(cover);
    g_dbus_proxy_call_with_unix_fd_list(cover->proxy, "Inhibit",
        g_variant_new("(ssss)", "handle-lid-switch", "Xun cover test", "Show the magnetic cover state", "block"),
        G_DBUS_CALL_FLAGS_NONE, 5000, NULL, NULL, cover_inhibited, cover);
}

void cover_init(void)
{
    CoverTest *cover = &device;
    cover->inhibitor = -1;
    cover->proxy = g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,
        NULL, "org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager", NULL, NULL);
    if (cover->proxy) {
        g_signal_connect(cover->proxy, "g-properties-changed", G_CALLBACK(cover_properties), cover);
        g_signal_connect(cover->proxy, "notify::g-name-owner", G_CALLBACK(cover_service_changed), cover);
    }
    cover_stop(cover);
    cover_update(cover);

}

void cover_end(void)
{
    cover_stop(&device);
}
