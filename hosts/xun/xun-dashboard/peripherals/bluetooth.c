#include "hardware.h"
#include <gio/gio.h>
typedef struct {
    GHashTable *rows;
    GDBusConnection *connection;
    GDBusObjectManager *manager;
    GCancellable *calls;
    gboolean receiving;
} BleTest;

static BleTest device;

#define BLE_SERVICE "org.bluez"
#define BLE_ADAPTER "/org/bluez/hci0"
#define BLE_ADAPTER_IFACE "org.bluez.Adapter1"
#define BLE_DEVICE_IFACE "org.bluez.Device1"

static void ble_disconnect(BleTest *ble)
{
    ble->receiving = FALSE;
    if (ble->calls)
        g_cancellable_cancel(ble->calls);
    g_clear_object(&ble->calls);
    g_clear_object(&ble->manager);
    if (ble->connection) {
        // BlueZ releases discovery and its filter when this private bus client disconnects.
        g_dbus_connection_close(ble->connection, NULL, NULL, NULL);
        g_clear_object(&ble->connection);
    }
}

static void ble_stop(BleTest *ble, const char *status)
{
    ble_disconnect(ble);
    report_text("bleButton", "Start BLE scan");
    report_text("ble", status);
}

static void ble_show_device(BleTest *ble, GDBusProxy *device)
{
    if (!ble->receiving)
        return;
    g_autoptr(GVariant) adapter = g_dbus_proxy_get_cached_property(device, "Adapter");
    g_autoptr(GVariant) rssi = g_dbus_proxy_get_cached_property(device, "RSSI");
    g_autoptr(GVariant) address = g_dbus_proxy_get_cached_property(device, "Address");
    if (!adapter || !rssi || !address || !g_str_equal(g_variant_get_string(adapter, NULL), BLE_ADAPTER))
        return;
    const char *path = g_dbus_proxy_get_object_path(device);
    g_hash_table_add(ble->rows, g_strdup(path));
    g_autoptr(GVariant) alias = g_dbus_proxy_get_cached_property(device, "Alias");
    const char *id = g_variant_get_string(address, NULL);
    const char *name = alias ? g_variant_get_string(alias, NULL) : id;
    int signal_dbm = g_variant_get_int16(rssi);
    g_autofree char *text = *name && !g_str_equal(name, id) ?
        g_strdup_printf("%s\n%s   %d dBm", name, id, signal_dbm) :
        g_strdup_printf("%s   %d dBm", id, signal_dbm);
    report_device(path, text);
    report_text("ble", "Scanning for nearby BLE devices…");
}

static void ble_device_added(GDBusObjectManager *manager, GDBusObject *object, gpointer data)
{
    (void)manager;
    g_autoptr(GDBusInterface) device = g_dbus_object_get_interface(object, BLE_DEVICE_IFACE);
    if (device)
        ble_show_device(data, G_DBUS_PROXY(device));
}

static void ble_properties(GDBusObjectManagerClient *manager, GDBusObjectProxy *object,
    GDBusProxy *proxy, GVariant *changed, const char *const *invalidated, gpointer data)
{
    (void)manager;
    (void)object;
    (void)invalidated;
    BleTest *ble = data;
    const char *path = g_dbus_proxy_get_object_path(proxy);
    const char *interface = g_dbus_proxy_get_interface_name(proxy);
    if (g_str_equal(interface, BLE_DEVICE_IFACE)) {
        g_autoptr(GVariant) rssi = g_variant_lookup_value(changed, "RSSI", G_VARIANT_TYPE_INT16);
        if (rssi || g_hash_table_contains(ble->rows, path))
            ble_show_device(ble, proxy);
    } else if (g_str_equal(interface, BLE_ADAPTER_IFACE) && g_str_equal(path, BLE_ADAPTER)) {
        gboolean powered;
        if (g_variant_lookup(changed, "Powered", "b", &powered) && !powered)
            ble_stop(ble, "Bluetooth was turned off.");
    }
}

static void ble_owner_changed(GDBusObjectManagerClient *manager, GParamSpec *property, gpointer data)
{
    (void)property;
    g_autofree char *owner = g_dbus_object_manager_client_get_name_owner(manager);
    if (!owner)
        ble_stop(data, "Bluetooth service disconnected.");
}

static void ble_started(GObject *source, GAsyncResult *result, gpointer data)
{
    BleTest *ble = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    if (source != G_OBJECT(ble->connection))
        return;
    if (!reply)
        ble_stop(ble, error->message);
    else if (!g_hash_table_size(ble->rows))
        report_text("ble", "Scanning. No devices found yet.");
}

static void ble_filtered(GObject *source, GAsyncResult *result, gpointer data)
{
    BleTest *ble = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
    if (source != G_OBJECT(ble->connection))
        return;
    if (!reply) {
        ble_stop(ble, error->message);
        return;
    }
    ble->receiving = TRUE;
    g_dbus_connection_call(ble->connection, BLE_SERVICE, BLE_ADAPTER, BLE_ADAPTER_IFACE, "StartDiscovery",
        NULL, NULL, G_DBUS_CALL_FLAGS_NONE, 8000, ble->calls, ble_started, ble);
}

static void ble_managed(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    BleTest *ble = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GDBusObjectManager) manager = g_dbus_object_manager_client_new_finish(result, &error);
    if (!manager) {
        if (!g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
            ble_stop(ble, error->message);
        return;
    }
    if (g_dbus_object_manager_client_get_connection(G_DBUS_OBJECT_MANAGER_CLIENT(manager)) != ble->connection)
        return;
    ble->manager = g_steal_pointer(&manager);
    g_autoptr(GDBusInterface) adapter = g_dbus_object_manager_get_interface(ble->manager, BLE_ADAPTER, BLE_ADAPTER_IFACE);
    g_autoptr(GVariant) powered = adapter ? g_dbus_proxy_get_cached_property(G_DBUS_PROXY(adapter), "Powered") : NULL;
    if (!powered || !g_variant_get_boolean(powered)) {
        ble_stop(ble, powered ? "Bluetooth is turned off." : "No Bluetooth adapter found.");
        return;
    }
    g_signal_connect(ble->manager, "object-added", G_CALLBACK(ble_device_added), ble);
    g_signal_connect(ble->manager, "interface-proxy-properties-changed", G_CALLBACK(ble_properties), ble);
    g_signal_connect(ble->manager, "notify::name-owner", G_CALLBACK(ble_owner_changed), ble);
    GVariantBuilder filter;
    g_variant_builder_init(&filter, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&filter, "{sv}", "Transport", g_variant_new_string("le"));
    g_variant_builder_add(&filter, "{sv}", "DuplicateData", g_variant_new_boolean(FALSE));
    g_dbus_connection_call(ble->connection, BLE_SERVICE, BLE_ADAPTER, BLE_ADAPTER_IFACE, "SetDiscoveryFilter",
        g_variant_new("(a{sv})", &filter), NULL, G_DBUS_CALL_FLAGS_NONE, 5000, ble->calls, ble_filtered, ble);
}

void ble_toggle(void)
{
    BleTest *ble = &device;
    if (ble->connection) {
        ble_stop(ble, "Scan stopped.");
        return;
    }
    g_autoptr(GError) error = NULL;
    g_autofree char *address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (address)
        ble->connection = g_dbus_connection_new_for_address_sync(address,
            G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
            NULL, NULL, &error);
    if (!ble->connection) {
        report_text("ble", error->message);
        return;
    }
    if (!ble->rows)
        ble->rows = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_hash_table_remove_all(ble->rows);
    report_device(NULL, NULL);
    report_text("bleButton", "Stop BLE scan");
    report_text("ble", "Starting scan…");
    ble->calls = g_cancellable_new();
    g_dbus_object_manager_client_new(ble->connection, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
        BLE_SERVICE, "/", NULL, NULL, NULL, ble->calls, ble_managed, ble);
}

void ble_end(void)
{
    if (device.connection)
        ble_stop(&device, "Scan stopped.");
}
