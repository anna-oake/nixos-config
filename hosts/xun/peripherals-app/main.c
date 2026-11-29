#define _POSIX_C_SOURCE 200809L
#include <gtk/gtk.h>
#include <gio/gunixfdlist.h>
#include <glib/gstdio.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>
#include <libssc.h>
#include <math.h>
#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>
#include <signal.h>

#define MOTION_HISTORY (10 * G_USEC_PER_SEC)
#define MOTION_SAMPLES 256

typedef struct {
    gint64 time;
    float axis[3];
} MotionSample;

typedef struct {
    GtkWidget *page;
    GtkWidget *plots[3];
    GtkLabel *values[3];
    GtkLabel *status;
    GtkButton *button;
    SSCSensorAccelerometer *sensor;
    GCancellable *discovery;
    guint watchdog;
    gboolean busy;
    gboolean requested;
    MotionSample history[MOTION_SAMPLES];
    guint count, next;
} Motion;

typedef struct {
    GtkPicture *preview;
    GtkLabel *status;
    GtkWidget *stop;
    GstElement *pipeline;
    GstAppSink *sink;
    guint timer;
    gint64 last_frame;
    gint64 last_report;
    guint64 rendered;
} CameraTest;

typedef struct {
    GtkLabel *value;
    GtkButton *button;
    GDBusProxy *proxy;
    guint request;
    gboolean active;
} LightTest;

typedef struct {
    GtkLabel *state;
    GtkLabel *status;
    GtkButton *button;
    GDBusProxy *proxy;
    int inhibitor;
    gboolean pending;
    gboolean requested;
} CoverTest;

typedef struct {
    GtkLabel *status;
    GtkButton *button;
    GtkListBox *results;
    GHashTable *rows;
    GDBusConnection *connection;
    GDBusObjectManager *manager;
    GCancellable *calls;
    gboolean receiving;
} BleTest;

typedef enum { AUDIO_BUILTIN, AUDIO_WIRED, AUDIO_ROUTE_COUNT } AudioRoute;
typedef enum { AUDIO_LEFT, AUDIO_RIGHT, AUDIO_RECORD, AUDIO_PLAYBACK, AUDIO_ACTION_COUNT } AudioAction;

typedef struct {
    GtkWidget *buttons[AUDIO_ACTION_COUNT];
    GtkLabel *status;
    char *recording;
    gboolean recorded;
    gboolean outputs_ready;
    gboolean inputs_ready;
} AudioTest;

static const char *const audio_outputs[AUDIO_ROUTE_COUNT] = {
    "alsa_output.platform-sound.HiFi__Speaker__sink",
    "alsa_output.platform-sound.HiFi__Headphones__sink",
};
static const char *const audio_inputs[AUDIO_ROUTE_COUNT] = {
    "alsa_input.platform-sound.HiFi__Mic__source",
    "alsa_input.platform-sound.HiFi__HeadsetMic__source",
};

typedef struct {
    GtkWidget *canvas;
    GtkLabel *touch_count;
    GtkLabel *keys;
    GHashTable *touches;
    guint peak;
    gboolean touchscreen_present;
    gboolean touch_started;
    gboolean keys_started;

    AudioTest audio_tests[AUDIO_ROUTE_COUNT];
    GtkRange *volume;
    GtkLabel *jack_status;
    pa_glib_mainloop *audio_loop;
    pa_context *audio_context;
    gboolean output_scan[AUDIO_ROUTE_COUNT], input_scan[AUDIO_ROUTE_COUNT];
    int headphone_jack, mic_jack;
    guint route_refresh, route_reconnect;
    GSubprocess *audio;
    guint record_timer;
    char *scratch;

    GtkWidget *swatch;
    GtkLabel *color_name;
    GtkLabel *brightness;
    guint color;

    GtkLabel *status;
    GDBusProxy *battery;
    GDBusProxy *bluetooth;
    Motion motion;
    CameraTest camera;
    LightTest light;
    CoverTest cover;
    BleTest ble;
} App;

#define RECORD_SAMPLES 192000

typedef graphene_point_t Contact;

typedef struct {
    GtkWidget parent;
    GHashTable *touches;
} TouchCanvas;

typedef GtkWidgetClass TouchCanvasClass;

G_DEFINE_TYPE(TouchCanvas, touch_canvas, GTK_TYPE_WIDGET)

static void touch_canvas_snapshot(GtkWidget *widget, GtkSnapshot *snapshot)
{
    TouchCanvas *canvas = (TouchCanvas *)widget;
    float width = gtk_widget_get_width(widget);
    float height = gtk_widget_get_height(widget);
    const GdkRGBA background = { .07, .11, .13, 1 };
    const GdkRGBA grid = { .24, .31, .33, 1 };
    const GdkRGBA dot = { .54, .94, .81, 1 };

    gtk_snapshot_append_color(snapshot, &background, &GRAPHENE_RECT_INIT(0, 0, width, height));
    for (int i = 1; i < 8; i++) {
        gtk_snapshot_append_color(snapshot, &grid, &GRAPHENE_RECT_INIT(width * i / 8, 0, 1, height));
        gtk_snapshot_append_color(snapshot, &grid, &GRAPHENE_RECT_INIT(0, height * i / 8, width, 1));
    }

    GHashTableIter iter;
    gpointer item;
    g_hash_table_iter_init(&iter, canvas->touches);
    while (g_hash_table_iter_next(&iter, NULL, &item)) {
        Contact *contact = item;
        graphene_rect_t bounds = GRAPHENE_RECT_INIT(contact->x - 26, contact->y - 26, 52, 52);
        GskRoundedRect circle;
        gsk_rounded_rect_init_from_rect(&circle, &bounds, 26);
        gtk_snapshot_push_rounded_clip(snapshot, &circle);
        gtk_snapshot_append_color(snapshot, &dot, &bounds);
        gtk_snapshot_pop(snapshot);
    }
}

static void touch_canvas_class_init(TouchCanvasClass *class)
{
    class->snapshot = touch_canvas_snapshot;
}

static void touch_canvas_init(TouchCanvas *canvas)
{
    gtk_widget_set_overflow(GTK_WIDGET(canvas), GTK_OVERFLOW_HIDDEN);
}

static const struct {
    const char *name;
    double r, g, b;
} colors[] = {
    { "White", 1, 1, 1 }, { "Black", 0, 0, 0 }, { "Red", 1, 0, 0 },
    { "Green", 0, 1, 0 }, { "Blue", 0, 0, 1 }, { "Gray", 0.5, 0.5, 0.5 },
};

static GtkLabel *label(GtkBox *box, const char *text)
{
    GtkLabel *result = GTK_LABEL(gtk_label_new(text));
    gtk_label_set_xalign(result, 0);
    gtk_label_set_wrap(result, TRUE);
    gtk_box_append(box, GTK_WIDGET(result));
    return result;
}

static GtkButton *button(GtkBox *box, const char *text, GCallback clicked, App *app)
{
    GtkButton *result = GTK_BUTTON(gtk_button_new_with_label(text));
    gtk_widget_set_size_request(GTK_WIDGET(result), -1, 52);
    g_signal_connect(result, "clicked", clicked, app);
    gtk_box_append(box, GTK_WIDGET(result));
    return result;
}

static GtkBox *page(GtkStack *stack, const char *name, const char *title)
{
    GtkBox *box = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 14));
    gtk_stack_add_titled(stack, GTK_WIDGET(box), name, title);
    return box;
}

static void update_touches(App *app)
{
    guint count = g_hash_table_size(app->touches);
    app->peak = MAX(app->peak, count);
    g_autofree char *text = g_strdup_printf(
        "%u down  /  %u peak%s", count, app->peak,
        app->touchscreen_present ? "" : "  ·  No touchscreen reported by Wayland");
    gtk_label_set_text(app->touch_count, text);
    gtk_widget_queue_draw(app->canvas);
}

static void start_touch(GtkButton *sender, gpointer data)
{
    App *app = data;
    app->touch_started = TRUE;
    app->peak = 0;
    g_hash_table_remove_all(app->touches);
    gtk_button_set_label(sender, "Reset touch count");
    update_touches(app);
}

static gboolean touch_event(GtkEventControllerLegacy *controller, GdkEvent *event, gpointer data)
{
    (void)controller;
    App *app = data;
    if (!app->touch_started)
        return FALSE;
    GdkEventType type = gdk_event_get_event_type(event);
    GdkEventSequence *sequence = gdk_event_get_event_sequence(event);
    gboolean count_changed;
    if (type == GDK_TOUCH_END || type == GDK_TOUCH_CANCEL) {
        count_changed = g_hash_table_remove(app->touches, sequence);
    } else if (type == GDK_TOUCH_BEGIN || type == GDK_TOUCH_UPDATE) {
        double x, y, tx, ty;
        GtkNative *native = gtk_widget_get_native(app->canvas);
        graphene_point_t local;
        if (!gdk_event_get_position(event, &x, &y))
            return FALSE;
        gtk_native_get_surface_transform(native, &tx, &ty);
        graphene_point_t surface = GRAPHENE_POINT_INIT(x + tx, y + ty);
        if (!gtk_widget_compute_point(GTK_WIDGET(native), app->canvas, &surface, &local))
            return FALSE;
        Contact *contact = g_hash_table_lookup(app->touches, sequence);
        count_changed = !contact || !app->touchscreen_present;
        if (!contact) {
            contact = g_new(Contact, 1);
            g_hash_table_insert(app->touches, sequence, contact);
        }
        *contact = local;
        app->touchscreen_present = TRUE;
    } else {
        return FALSE;
    }
    if (count_changed)
        update_touches(app);
    else
        gtk_widget_queue_draw(app->canvas);
    return TRUE;
}

static void touchscreen_changed(GdkSeat *seat, GdkDevice *device, gpointer data)
{
    (void)device;
    App *app = data;
    app->touchscreen_present = (gdk_seat_get_capabilities(seat) & GDK_SEAT_CAPABILITY_TOUCH) != 0;
    if (!app->touchscreen_present)
        g_hash_table_remove_all(app->touches);
    update_touches(app);
}

static gboolean key_pressed(GtkEventControllerKey *controller, guint keyval,
                            guint keycode, GdkModifierType modifiers, gpointer data)
{
    (void)controller;
    (void)modifiers;
    App *app = data;
    if (!app->keys_started)
        return FALSE;
    const char *name = gdk_keyval_name(keyval);
    g_autofree char *text = g_strdup_printf("Last key  ·  %s (%u)", name ? name : "Unknown key", keycode);
    gtk_label_set_text(app->keys, text);
    return FALSE;
}

static void start_keys(GtkButton *sender, gpointer data)
{
    App *app = data;
    app->keys_started = TRUE;
    gtk_button_set_label(sender, "Reset key test");
    gtk_label_set_text(app->keys, "Waiting for a key…");
}

static void audio_controls(App *app)
{
    for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
        AudioTest *test = &app->audio_tests[route];
        gboolean output = !app->audio && test->outputs_ready &&
            (route == AUDIO_BUILTIN || app->headphone_jack == PA_PORT_AVAILABLE_YES);
        gboolean input = !app->audio && test->inputs_ready && test->recording &&
            (route == AUDIO_BUILTIN || app->mic_jack == PA_PORT_AVAILABLE_YES);
        gtk_widget_set_sensitive(test->buttons[AUDIO_LEFT], output);
        gtk_widget_set_sensitive(test->buttons[AUDIO_RIGHT], output);
        gtk_widget_set_sensitive(test->buttons[AUDIO_RECORD], input);
        gtk_widget_set_sensitive(test->buttons[AUDIO_PLAYBACK], output && test->recorded);
    }
    gtk_widget_set_sensitive(GTK_WIDGET(app->volume), !app->audio);

    const char *status = "Jack status unavailable.";
    if (app->headphone_jack == PA_PORT_AVAILABLE_NO)
        status = "No headphones plugged in.";
    else if (app->headphone_jack == PA_PORT_AVAILABLE_YES) {
        AudioTest *wired = &app->audio_tests[AUDIO_WIRED];
        if (!wired->outputs_ready)
            status = "Headphones detected. Waiting for the wired audio output.";
        else if (app->mic_jack == PA_PORT_AVAILABLE_YES)
            status = wired->inputs_ready ? "Headphones and headset mic detected." :
                "Headphones and headset mic detected. Waiting for the mic route.";
        else
            status = "Headphones detected. No headset mic detected.";
    }
    gtk_label_set_text(app->jack_status, status);
}

static void audio_ports(pa_context *context, const pa_card_info *card, int eol, void *data)
{
    (void)context;
    App *app = data;
    if (eol > 0)
        return;
    app->headphone_jack = app->mic_jack = PA_PORT_AVAILABLE_UNKNOWN;
    for (guint i = 0; card && i < card->n_ports; i++) {
        const pa_card_port_info *port = card->ports[i];
        if (g_str_equal(port->name, "[Out] Headphones"))
            app->headphone_jack = port->available;
        else if (g_str_equal(port->name, "[In] HeadsetMic"))
            app->mic_jack = port->available;
    }
    audio_controls(app);
}

static void audio_sinks(pa_context *context, const pa_sink_info *sink, int eol, void *data)
{
    (void)context;
    App *app = data;
    for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
        if (sink && g_str_equal(sink->name, audio_outputs[route]))
            app->output_scan[route] = TRUE;
        if (eol) {
            app->audio_tests[route].outputs_ready = eol > 0 && app->output_scan[route];
            app->output_scan[route] = FALSE;
        }
    }
    if (eol)
        audio_controls(app);
}

static void audio_sources(pa_context *context, const pa_source_info *source, int eol, void *data)
{
    (void)context;
    App *app = data;
    for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
        if (source && g_str_equal(source->name, audio_inputs[route]))
            app->input_scan[route] = TRUE;
        if (eol) {
            app->audio_tests[route].inputs_ready = eol > 0 && app->input_scan[route];
            app->input_scan[route] = FALSE;
        }
    }
    if (eol)
        audio_controls(app);
}

static gboolean audio_refresh(gpointer data)
{
    App *app = data;
    app->route_refresh = 0;
    if (pa_context_get_state(app->audio_context) != PA_CONTEXT_READY)
        return G_SOURCE_REMOVE;
    pa_operation *ops[] = {
        pa_context_get_card_info_by_name(app->audio_context, "alsa_card.platform-sound", audio_ports, app),
        pa_context_get_sink_info_list(app->audio_context, audio_sinks, app),
        pa_context_get_source_info_list(app->audio_context, audio_sources, app),
    };
    for (guint i = 0; i < G_N_ELEMENTS(ops); i++)
        if (ops[i])
            pa_operation_unref(ops[i]);
    return G_SOURCE_REMOVE;
}

static void audio_changed(pa_context *context, pa_subscription_event_type_t event, uint32_t index, void *data)
{
    (void)context;
    (void)event;
    (void)index;
    App *app = data;
    if (!app->route_refresh)
        app->route_refresh = g_timeout_add(150, audio_refresh, app);
}

static gboolean audio_connect(gpointer data);

static void audio_connected(pa_context *context, void *data)
{
    App *app = data;
    pa_context_state_t state = pa_context_get_state(context);
    if (state == PA_CONTEXT_READY) {
        pa_context_set_subscribe_callback(context, audio_changed, app);
        pa_operation *sub = pa_context_subscribe(context,
            PA_SUBSCRIPTION_MASK_CARD | PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SOURCE, NULL, NULL);
        if (sub)
            pa_operation_unref(sub);
        audio_refresh(app);
    } else if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
        app->headphone_jack = app->mic_jack = PA_PORT_AVAILABLE_UNKNOWN;
        for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
            app->audio_tests[route].outputs_ready = FALSE;
            app->audio_tests[route].inputs_ready = FALSE;
        }
        audio_controls(app);
        if (!app->route_reconnect)
            app->route_reconnect = g_timeout_add_seconds(2, audio_connect, app);
    }
}

static gboolean audio_connect(gpointer data)
{
    App *app = data;
    app->route_reconnect = 0;
    if (app->audio_context)
        pa_context_unref(app->audio_context);
    app->audio_context = pa_context_new(pa_glib_mainloop_get_api(app->audio_loop), "Xun peripheral tests");
    pa_context_set_state_callback(app->audio_context, audio_connected, app);
    if (pa_context_connect(app->audio_context, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0 &&
        !app->route_reconnect)
        app->route_reconnect = g_timeout_add_seconds(2, audio_connect, app);
    return G_SOURCE_REMOVE;
}

static gboolean stop_recording(gpointer data)
{
    App *app = data;
    app->record_timer = 0;
    g_subprocess_send_signal(app->audio, SIGINT);
    return G_SOURCE_REMOVE;
}

static void audio_done(GObject *object, GAsyncResult *result, gpointer data)
{
    App *app = data;
    GSubprocess *process = G_SUBPROCESS(object);
    AudioTest *test = g_object_get_data(object, "audio-test");
    g_autoptr(GError) error = NULL;
    g_autofree char *stderr_text = NULL;
    gboolean recording = GPOINTER_TO_INT(g_object_get_data(object, "recording"));
    if (app->record_timer)
        g_clear_handle_id(&app->record_timer, g_source_remove);

    gboolean communicated = g_subprocess_communicate_utf8_finish(
        process, result, NULL, &stderr_text, &error);
    GStatBuf info;
    /* pw-record exits nonzero even after saving all requested samples. */
    if (recording && communicated && g_stat(test->recording, &info) == 0 &&
        info.st_size >= 44 + RECORD_SAMPLES * 2) {
        test->recorded = TRUE;
        gtk_label_set_text(test->status, "Recording ready. Tap Play recording.");
    } else if (!recording && communicated && g_subprocess_get_successful(process)) {
        gtk_label_set_text(test->status, "Playback finished.");
    } else {
        const char *detail = error ? error->message : stderr_text;
        if (recording && (!detail || !*detail))
            detail = "The microphone did not deliver four seconds of audio.";
        g_autofree char *message = g_strdup_printf("%s failed%s%s", recording ? "Recording" : "Playback",
                                                  detail && *detail ? " · " : "", detail ? detail : "");
        gtk_label_set_text(test->status, message);
    }
    g_clear_object(&app->audio);
    audio_controls(app);
}

static void audio_action(GtkButton *sender, gpointer data)
{
    App *app = data;
    if (!gtk_widget_is_sensitive(GTK_WIDGET(sender)) || app->audio)
        return;
    AudioRoute route = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(sender), "route"));
    AudioAction action = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(sender), "action"));
    AudioTest *test = &app->audio_tests[route];
    gboolean recording = action == AUDIO_RECORD;
    const char *file = action == AUDIO_LEFT ? TONE_DIR "/left.wav" :
        action == AUDIO_RIGHT ? TONE_DIR "/right.wav" : test->recording;
    if (!file) {
        gtk_label_set_text(test->status, "Could not create a temporary recording directory.");
        return;
    }

    g_autoptr(GError) error = NULL;
    const char *strict_target = "{ \"node.dont-fallback\": true, \"node.dont-reconnect\": true }";
    const char *record[] = {
        PIPEWIRE_BIN "/pw-record", "--target", audio_inputs[route], "--properties", strict_target,
        "--rate=48000", "--channels=1", "--channel-map=FL",
        "--format=s16", "--sample-count=" G_STRINGIFY(RECORD_SAMPLES), file, NULL
    };
    char level[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(level, sizeof(level), "%.2f", gtk_range_get_value(app->volume) / 100.0);
    const char *play[] = { PIPEWIRE_BIN "/pw-play", "--target", audio_outputs[route],
        "--properties", strict_target, "--volume", level, file, NULL };
    if (recording) {
        test->recorded = FALSE;
        g_unlink(test->recording);
    }
    app->audio = g_subprocess_newv(recording ? record : play, G_SUBPROCESS_FLAGS_STDERR_PIPE, &error);
    if (!app->audio) {
        gtk_label_set_text(test->status, error->message);
        audio_controls(app);
        return;
    }
    g_object_set_data(G_OBJECT(app->audio), "recording", GINT_TO_POINTER(recording));
    g_object_set_data(G_OBJECT(app->audio), "audio-test", test);
    app->record_timer = g_timeout_add_seconds(8, stop_recording, app);
    audio_controls(app);
    gtk_label_set_text(test->status, recording ? "Recording for four seconds…" : "Playing…");
    g_subprocess_communicate_utf8_async(app->audio, NULL, NULL, audio_done, app);
}

static char *format_volume(GtkScale *scale, double value, gpointer data)
{
    (void)scale;
    (void)data;
    return g_strdup_printf("%.0f%%", value);
}

static void audio_section(GtkBox *box, App *app, AudioRoute route, const char *title)
{
    AudioTest *test = &app->audio_tests[route];
    gtk_widget_add_css_class(GTK_WIDGET(label(box, title)), "title-3");
    if (route == AUDIO_WIRED)
        app->jack_status = label(box, "Checking the jack…");
    const char *const labels[AUDIO_ACTION_COUNT] = {
        "Play left tone", "Play right tone",
        route == AUDIO_WIRED ? "Record headset mic" : "Record microphone", "Play recording",
    };
    GtkBox *row = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8));
    gtk_box_set_homogeneous(row, TRUE);
    gtk_box_append(box, GTK_WIDGET(row));
    for (guint action = 0; action < AUDIO_ACTION_COUNT; action++) {
        GtkButton *control = button(row, labels[action], G_CALLBACK(audio_action), app);
        g_autofree char *name = g_strdup_printf("%s: %s", title, labels[action]);
        gtk_accessible_update_property(GTK_ACCESSIBLE(control), GTK_ACCESSIBLE_PROPERTY_LABEL, name, -1);
        g_object_set_data(G_OBJECT(control), "route", GUINT_TO_POINTER(route));
        g_object_set_data(G_OBJECT(control), "action", GUINT_TO_POINTER(action));
        test->buttons[action] = GTK_WIDGET(control);
    }
    test->status = label(box, "");
}

static void draw_color(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data)
{
    (void)area;
    (void)w;
    (void)h;
    App *app = data;
    cairo_set_source_rgb(cr, colors[app->color].r, colors[app->color].g, colors[app->color].b);
    cairo_paint(cr);
}

static void next_color(GtkButton *sender, gpointer data)
{
    (void)sender;
    App *app = data;
    app->color = (app->color + 1) % G_N_ELEMENTS(colors);
    gtk_widget_queue_draw(app->swatch);
    gtk_label_set_text(app->color_name, colors[app->color].name);
}

static void brightness_done(GObject *object, GAsyncResult *result, gpointer data)
{
    GtkLabel *status = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(object), result, &error);
    gtk_label_set_text(status, reply ? "Brightness set." : error->message);
    g_object_unref(status);
}

static void set_brightness(GtkButton *sender, gpointer data)
{
    App *app = data;
    g_autoptr(GError) error = NULL;
    g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &error);
    if (!bus) {
        gtk_label_set_text(app->brightness, error->message);
        return;
    }
    guint level = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(sender), "level"));
    gtk_label_set_text(app->brightness, "Setting brightness…");
    g_dbus_connection_call(bus, "org.freedesktop.login1", "/org/freedesktop/login1/session/auto",
                           "org.freedesktop.login1.Session", "SetBrightness",
                           g_variant_new("(ssu)", "backlight", "5e94000.dsi.0", level),
                           NULL, G_DBUS_CALL_FLAGS_NONE, 3000, NULL,
                           brightness_done, g_object_ref(app->brightness));
}

static void update_status(App *app)
{
    g_autoptr(GVariant) state = app->battery ?
        g_dbus_proxy_get_cached_property(app->battery, "State") : NULL;
    g_autoptr(GVariant) percentage = app->battery ?
        g_dbus_proxy_get_cached_property(app->battery, "Percentage") : NULL;
    g_autoptr(GVariant) present = app->battery ?
        g_dbus_proxy_get_cached_property(app->battery, "IsPresent") : NULL;
    g_autoptr(GVariant) powered = app->bluetooth ?
        g_dbus_proxy_get_cached_property(app->bluetooth, "Powered") : NULL;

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
    g_autofree char *text = g_strdup_printf("Battery  ·  %s\nNetwork  ·  %s\nBluetooth adapter  ·  %s",
        battery, network[connection], powered ? (g_variant_get_boolean(powered) ? "on" : "off") : "unavailable");
    gtk_label_set_text(app->status, text);
}

static void status_changed(GDBusProxy *proxy, GVariant *changed, const char *const *invalidated, gpointer data)
{
    (void)proxy;
    (void)changed;
    (void)invalidated;
    update_status(data);
}

static void network_changed(GNetworkMonitor *monitor, GParamSpec *property, gpointer data)
{
    (void)monitor;
    (void)property;
    update_status(data);
}

static void refresh_status(GtkButton *sender, gpointer data)
{
    (void)sender;
    update_status(data);
}

static GDBusProxy *watch_status(const char *name, const char *path, const char *interface, App *app)
{
    GDBusProxy *proxy = g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE,
                                                     NULL, name, path, interface, NULL, NULL);
    if (proxy)
        g_signal_connect(proxy, "g-properties-changed", G_CALLBACK(status_changed), app);
    return proxy;
}

static void draw_motion(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    Motion *motion = data;
    guint axis = GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(area), "axis"));
    const double colors[][3] = {
        { .54, .94, .81 }, { .55, .77, 1 }, { 1, .76, .45 },
    };
    cairo_set_source_rgb(cr, .07, .11, .13);
    cairo_paint(cr);
    cairo_set_line_width(cr, 1);
    for (int i = 1; i < 5; i++) {
        double x = width * i / 5.0;
        cairo_move_to(cr, x, 0);
        cairo_line_to(cr, x, height);
    }
    for (int i = 1; i < 4; i++) {
        double y = height * i / 4.0;
        cairo_move_to(cr, 0, y);
        cairo_line_to(cr, width, y);
    }
    cairo_set_source_rgb(cr, .24, .31, .33);
    cairo_stroke(cr);

    if (motion->count < 2)
        return;

    int newest = (motion->next + MOTION_SAMPLES - 1) % MOTION_SAMPLES;
    gint64 start = motion->history[newest].time - MOTION_HISTORY;
    guint oldest = (motion->next + MOTION_SAMPLES - motion->count) % MOTION_SAMPLES;
    for (guint i = 0; i < motion->count; i++) {
        MotionSample *sample = &motion->history[(oldest + i) % MOTION_SAMPLES];
        double x = (width - 1) * (sample->time - start) / (double)MOTION_HISTORY;
        double y = (height - 1) * (.5 - sample->axis[axis] / 40.0);
        cairo_line_to(cr, x, y);
    }
    cairo_set_source_rgb(cr, colors[axis][0], colors[axis][1], colors[axis][2]);
    cairo_set_line_width(cr, 2);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke(cr);
}

static void motion_measurement(SSCSensorAccelerometer *sensor, float x, float y, float z, gpointer data)
{
    (void)sensor;
    Motion *motion = data;
    if (!isfinite(x) || !isfinite(y) || !isfinite(z))
        return;
    motion->history[motion->next] = (MotionSample){ g_get_monotonic_time(), { x, y, z } };
    motion->next = (motion->next + 1) % MOTION_SAMPLES;
    motion->count = MIN(motion->count + 1, MOTION_SAMPLES);
    for (guint axis = 0; axis < 3; axis++) {
        float value = (float[]){ x, y, z }[axis];
        g_autofree char *text = g_strdup_printf("%c  %+.2f m/s²", "XYZ"[axis], value);
        gtk_label_set_text(motion->values[axis], text);
        gtk_widget_queue_draw(motion->plots[axis]);
    }
}

static gboolean motion_check_samples(gpointer data)
{
    Motion *motion = data;
    guint latest = (motion->next + MOTION_SAMPLES - 1) % MOTION_SAMPLES;
    gboolean live = motion->count && g_get_monotonic_time() - motion->history[latest].time < 2 * G_USEC_PER_SEC;
    gtk_label_set_text(motion->status, live ? "Tilt the tablet to move the traces." : "No recent samples.");
    return G_SOURCE_CONTINUE;
}

static void motion_idle(Motion *motion, const char *status)
{
    motion->busy = FALSE;
    motion->requested = FALSE;
    g_clear_object(&motion->sensor);
    if (motion->page) {
        gtk_button_set_label(motion->button, "Start accelerometer test");
        gtk_widget_set_sensitive(GTK_WIDGET(motion->button), TRUE);
        gtk_label_set_text(motion->status, status);
    }
}

static void motion_closed(GObject *source, GAsyncResult *result, gpointer data)
{
    ssc_sensor_accelerometer_close_finish(SSC_SENSOR_ACCELEROMETER(source), result, NULL);
    motion_idle(data, "Stopped.");
}

static void motion_stop(Motion *motion)
{
    motion->requested = FALSE;
    if (motion->discovery)
        g_cancellable_cancel(motion->discovery);
    if (motion->busy) {
        gtk_widget_set_sensitive(GTK_WIDGET(motion->button), FALSE);
        return;
    }
    if (!motion->sensor)
        return;

    motion->busy = TRUE;
    g_clear_handle_id(&motion->watchdog, g_source_remove);
    g_signal_handlers_disconnect_by_data(motion->sensor, motion);
    gtk_widget_set_sensitive(GTK_WIDGET(motion->button), FALSE);
    ssc_sensor_accelerometer_close(motion->sensor, NULL, motion_closed, motion);
}

static void motion_opened(GObject *source, GAsyncResult *result, gpointer data)
{
    Motion *motion = data;
    g_autoptr(GError) error = NULL;
    motion->busy = FALSE;
    if (!ssc_sensor_accelerometer_open_finish(SSC_SENSOR_ACCELEROMETER(source), result, &error)) {
        motion_idle(motion, error ? error->message : "Could not start the accelerometer.");
        return;
    }
    if (!motion->requested) {
        motion_stop(motion);
        return;
    }

    g_signal_connect(source, "measurement", G_CALLBACK(motion_measurement), motion);
    motion->watchdog = g_timeout_add_seconds(1, motion_check_samples, motion);
    gtk_button_set_label(motion->button, "Stop accelerometer test");
    gtk_widget_set_sensitive(GTK_WIDGET(motion->button), TRUE);
    gtk_label_set_text(motion->status, "Waiting for samples…");
}

static void motion_discovered(GObject *source, GAsyncResult *result, gpointer data)
{
    (void)source;
    Motion *motion = data;
    g_autoptr(GError) error = NULL;
    motion->sensor = ssc_sensor_accelerometer_new_finish(result, &error);
    g_clear_object(&motion->discovery);
    if (!motion->requested)
        motion_idle(motion, "Stopped.");
    else if (!motion->sensor)
        motion_idle(motion, error ? error->message : "Accelerometer unavailable.");
    else
        ssc_sensor_accelerometer_open(motion->sensor, NULL, motion_opened, motion);
}

static void motion_toggle(GtkButton *sender, gpointer data)
{
    App *app = data;
    Motion *motion = &app->motion;
    if (motion->requested) {
        motion_stop(motion);
        return;
    }

    motion->busy = motion->requested = TRUE;
    motion->count = motion->next = 0;
    for (guint axis = 0; axis < 3; axis++) {
        char text[] = { "XYZ"[axis], 0 };
        gtk_label_set_text(motion->values[axis], text);
        gtk_widget_queue_draw(motion->plots[axis]);
    }
    gtk_button_set_label(sender, "Cancel");
    gtk_label_set_text(motion->status, "Connecting to the accelerometer…");
    motion->discovery = g_cancellable_new();
    ssc_sensor_accelerometer_new(motion->discovery, motion_discovered, motion);
}

static void motion_unmap(GtkWidget *widget, gpointer data)
{
    (void)widget;
    motion_stop(data);
}

static void camera_stop(CameraTest *camera)
{
    g_clear_handle_id(&camera->timer, g_source_remove);
    if (camera->pipeline)
        gst_element_set_state(camera->pipeline, GST_STATE_NULL);
    gst_clear_object(&camera->sink);
    gst_clear_object(&camera->pipeline);
    gtk_picture_set_paintable(camera->preview, NULL);
    gtk_widget_set_sensitive(camera->stop, FALSE);
}

static gboolean camera_update(gpointer data)
{
    CameraTest *camera = data;
    g_autoptr(GstBus) bus = gst_element_get_bus(camera->pipeline);
    g_autoptr(GstMessage) message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR | GST_MESSAGE_EOS);
    gint64 now = g_get_monotonic_time();
    if (message || now - camera->last_frame > 5 * G_USEC_PER_SEC) {
        g_autoptr(GError) error = NULL;
        if (message && GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR)
            gst_message_parse_error(message, &error, NULL);
        camera->timer = 0;
        camera_stop(camera);
        gtk_label_set_text(camera->status, error ? error->message : "The camera stopped delivering frames.");
        return G_SOURCE_REMOVE;
    }

    g_autoptr(GstSample) sample = gst_app_sink_try_pull_sample(camera->sink, 0);
    GstVideoInfo info;
    GstVideoFrame frame;
    if (!sample || !gst_video_info_from_caps(&info, gst_sample_get_caps(sample)) ||
        !gst_video_frame_map(&frame, &info, gst_sample_get_buffer(sample), GST_MAP_READ))
        return G_SOURCE_CONTINUE;

    int width = GST_VIDEO_FRAME_WIDTH(&frame);
    int height = GST_VIDEO_FRAME_HEIGHT(&frame);
    int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
    if (stride >= width * 4) {
        g_autoptr(GBytes) pixels = g_bytes_new(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0), (gsize)stride * height);
        g_autoptr(GdkTexture) texture = gdk_memory_texture_new(width, height, GDK_MEMORY_R8G8B8A8, pixels, stride);
        gtk_picture_set_paintable(camera->preview, GDK_PAINTABLE(texture));
        camera->last_frame = now;
    }
    gst_video_frame_unmap(&frame);

    if (now - camera->last_report >= G_USEC_PER_SEC) {
        g_autoptr(GstStructure) stats = gst_base_sink_get_stats(GST_BASE_SINK(camera->sink));
        guint64 rendered = 0;
        gst_structure_get_uint64(stats, "rendered", &rendered);
        double fps = (rendered - camera->rendered) * (double)G_USEC_PER_SEC / (now - camera->last_report);
        g_autofree char *text = g_strdup_printf("%d × %d   %.1f fps", width, height, fps);
        gtk_label_set_text(camera->status, text);
        camera->rendered = rendered;
        camera->last_report = now;
    }
    return G_SOURCE_CONTINUE;
}

static void camera_start(GtkButton *sender, gpointer data)
{
    CameraTest *camera = &((App *)data)->camera;
    camera_stop(camera);
    const char *location = g_object_get_data(G_OBJECT(sender), "location");
    g_autoptr(GstDeviceProvider) provider = gst_device_provider_factory_get_by_name("libcameraprovider");
    GList *devices = provider ? gst_device_provider_get_devices(provider) : NULL;
    GstElement *source = NULL;
    for (GList *item = devices; item; item = item->next) {
        GstDevice *device = item->data;
        g_autoptr(GstStructure) properties = gst_device_get_properties(device);
        const char *position = properties ? gst_structure_get_string(properties, "api.libcamera.Location") : NULL;
        if (g_strcmp0(position, location) == 0) {
            source = gst_device_create_element(device, NULL);
            break;
        }
    }
    g_list_free_full(devices, gst_object_unref);
    if (!source) {
        gtk_label_set_text(camera->status, provider ? "This camera is unavailable." : "The libcamera plugin is unavailable.");
        return;
    }

    camera->pipeline = gst_pipeline_new(NULL);
    camera->sink = g_object_new(GST_TYPE_APP_SINK, "max-buffers", 1u, "drop", TRUE, "sync", FALSE, NULL);
    g_autoptr(GstCaps) caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "RGBA",
        "width", G_TYPE_INT, 640, "height", G_TYPE_INT, 480, NULL);
    gst_app_sink_set_caps(camera->sink, caps);
    gst_bin_add_many(GST_BIN(camera->pipeline), source, GST_ELEMENT(camera->sink), NULL);
    gst_object_ref(camera->sink);
    if (!gst_element_link(source, GST_ELEMENT(camera->sink))) {
        camera_stop(camera);
        gtk_label_set_text(camera->status, "Could not connect the camera to the preview.");
        return;
    }
    camera->last_report = camera->last_frame = g_get_monotonic_time();
    camera->rendered = 0;
    gtk_label_set_text(camera->status, "Starting camera…");
    gtk_widget_set_sensitive(camera->stop, TRUE);
    gst_element_set_state(camera->pipeline, GST_STATE_PLAYING);
    camera->timer = g_timeout_add(33, camera_update, camera);
}

static void camera_unmap(GtkWidget *widget, gpointer data)
{
    (void)widget;
    CameraTest *camera = &((App *)data)->camera;
    camera_stop(camera);
    gtk_label_set_text(camera->status, "Choose a camera to start the preview.");
}

static void light_stop(LightTest *light, const char *status)
{
    if (light->active)
        g_dbus_proxy_call(light->proxy, "ReleaseLight", NULL, G_DBUS_CALL_FLAGS_NONE, 8000, NULL, NULL, NULL);
    light->request++;
    light->active = FALSE;
    gtk_button_set_label(light->button, "Start light test");
    gtk_label_set_text(light->value, status);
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
    gtk_label_set_text(light->value, text);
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

static void light_toggle(GtkButton *sender, gpointer data)
{
    LightTest *light = &((App *)data)->light;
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
        gtk_label_set_text(light->value, "No ambient light sensor reported by the system.");
        return;
    }
    light->active = TRUE;
    gtk_button_set_label(sender, "Stop light test");
    gtk_label_set_text(light->value, "Waiting for a light reading…");
    LightClaim *claim = g_new(LightClaim, 1);
    *claim = (LightClaim){ light, ++light->request };
    g_dbus_proxy_call(light->proxy, "ClaimLight", NULL, G_DBUS_CALL_FLAGS_NONE, 8000,
        NULL, light_claimed, claim);
}

static void light_unmap(GtkWidget *widget, gpointer data)
{
    (void)widget;
    light_stop(&((App *)data)->light, "Ready.");
}

static void cover_stop(CoverTest *cover)
{
    cover->requested = FALSE;
    g_clear_fd(&cover->inhibitor, NULL);
    gtk_button_set_label(cover->button, "Start cover test");
    gtk_label_set_text(cover->status, "Start the test to keep the tablet awake when you close the cover.");
}

static void cover_update(CoverTest *cover)
{
    g_autoptr(GVariant) closed = cover->proxy ?
        g_dbus_proxy_get_cached_property(cover->proxy, "LidClosed") : NULL;
    gtk_label_set_text(cover->state, closed ?
        (g_variant_get_boolean(closed) ? "Cover closed" : "Cover open") : "Cover state unavailable");
    gtk_widget_set_sensitive(GTK_WIDGET(cover->button), closed && !cover->pending);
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
            gtk_button_set_label(cover->button, "Stop cover test");
            gtk_label_set_text(cover->status, "Suspend on cover close is paused.");
        } else {
            cover_stop(cover);
            gtk_label_set_text(cover->status, error ? error->message : "Could not pause suspend on cover close.");
        }
    }
    cover_update(cover);
}

static void cover_toggle(GtkButton *sender, gpointer data)
{
    (void)sender;
    CoverTest *cover = &((App *)data)->cover;
    if (cover->requested) {
        cover_stop(cover);
        return;
    }
    cover->requested = cover->pending = TRUE;
    gtk_label_set_text(cover->status, "Pausing suspend on cover close…");
    cover_update(cover);
    g_dbus_proxy_call_with_unix_fd_list(cover->proxy, "Inhibit",
        g_variant_new("(ssss)", "handle-lid-switch", "Xun cover test", "Show the magnetic cover state", "block"),
        G_DBUS_CALL_FLAGS_NONE, 5000, NULL, NULL, cover_inhibited, cover);
}

static void cover_unmap(GtkWidget *widget, gpointer data)
{
    (void)widget;
    cover_stop(&((App *)data)->cover);
}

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
    gtk_button_set_label(ble->button, "Start BLE scan");
    gtk_label_set_text(ble->status, status);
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
    GtkLabel *row = g_hash_table_lookup(ble->rows, path);
    if (!row) {
        row = GTK_LABEL(gtk_label_new(NULL));
        gtk_label_set_xalign(row, 0);
        gtk_label_set_wrap(row, TRUE);
        gtk_widget_set_margin_top(GTK_WIDGET(row), 8);
        gtk_widget_set_margin_bottom(GTK_WIDGET(row), 8);
        gtk_widget_set_margin_start(GTK_WIDGET(row), 12);
        gtk_widget_set_margin_end(GTK_WIDGET(row), 12);
        gtk_list_box_append(ble->results, GTK_WIDGET(row));
        g_hash_table_insert(ble->rows, g_strdup(path), g_object_ref(row));
    }
    g_autoptr(GVariant) alias = g_dbus_proxy_get_cached_property(device, "Alias");
    const char *id = g_variant_get_string(address, NULL);
    const char *name = alias ? g_variant_get_string(alias, NULL) : id;
    int signal_dbm = g_variant_get_int16(rssi);
    g_autofree char *text = *name && !g_str_equal(name, id) ?
        g_strdup_printf("%s\n%s   %d dBm", name, id, signal_dbm) :
        g_strdup_printf("%s   %d dBm", id, signal_dbm);
    gtk_label_set_text(row, text);
    gtk_label_set_text(ble->status, "Scanning for nearby BLE devices…");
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
        gtk_label_set_text(ble->status, "Scanning. No devices found yet.");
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

static void ble_toggle(GtkButton *sender, gpointer data)
{
    BleTest *ble = &((App *)data)->ble;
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
        gtk_label_set_text(ble->status, error->message);
        return;
    }
    g_hash_table_remove_all(ble->rows);
    gtk_list_box_remove_all(ble->results);
    gtk_button_set_label(sender, "Stop BLE scan");
    gtk_label_set_text(ble->status, "Starting scan…");
    ble->calls = g_cancellable_new();
    g_dbus_object_manager_client_new(ble->connection, G_DBUS_OBJECT_MANAGER_CLIENT_FLAGS_DO_NOT_AUTO_START,
        BLE_SERVICE, "/", NULL, NULL, NULL, ble->calls, ble_managed, ble);
}

static void ble_unmap(GtkWidget *widget, gpointer data)
{
    (void)widget;
    BleTest *ble = &((App *)data)->ble;
    if (ble->connection)
        ble_stop(ble, "Scan stopped.");
}

static void activate(GtkApplication *application, gpointer data)
{
    App *app = data;
    GtkWindow *window = gtk_application_get_active_window(application);
    if (window) {
        gtk_window_present(window);
        return;
    }

    window = GTK_WINDOW(gtk_application_window_new(application));
    gtk_window_set_title(window, "Tablet peripherals");
    GtkBox *root = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 14));
    gtk_widget_set_margin_start(GTK_WIDGET(root), 20);
    gtk_widget_set_margin_end(GTK_WIDGET(root), 20);
    gtk_widget_set_margin_top(GTK_WIDGET(root), 20);
    gtk_widget_set_margin_bottom(GTK_WIDGET(root), 20);
    gtk_window_set_child(window, GTK_WIDGET(root));
    gtk_widget_add_css_class(GTK_WIDGET(label(root, "Tablet peripherals")), "title-1");

    GtkStack *stack = GTK_STACK(gtk_stack_new());
    gtk_stack_set_hhomogeneous(stack, FALSE);
    gtk_stack_set_vhomogeneous(stack, FALSE);
    gtk_widget_set_vexpand(GTK_WIDGET(stack), TRUE);
    gtk_box_append(root, GTK_WIDGET(stack));

    GtkBox *touch = page(stack, "touch", "Touch");
    label(touch, "Place several fingers on the grid and drag them to the edges.");
    app->touch_count = label(touch, "");
    TouchCanvas *canvas = g_object_new(touch_canvas_get_type(), NULL);
    canvas->touches = app->touches;
    app->canvas = GTK_WIDGET(canvas);
    gtk_widget_set_vexpand(app->canvas, TRUE);
    gtk_box_append(touch, app->canvas);
    GtkEventController *legacy = gtk_event_controller_legacy_new();
    g_signal_connect(legacy, "event", G_CALLBACK(touch_event), app);
    gtk_widget_add_controller(app->canvas, legacy);
    GdkSeat *seat = gdk_display_get_default_seat(gtk_widget_get_display(app->canvas));
    g_signal_connect(seat, "device-added", G_CALLBACK(touchscreen_changed), app);
    g_signal_connect(seat, "device-removed", G_CALLBACK(touchscreen_changed), app);
    touchscreen_changed(seat, NULL, app);
    button(touch, "Start touch test", G_CALLBACK(start_touch), app);

    GtkBox *audio_page = page(stack, "audio", "Audio");
    GtkScrolledWindow *audio_scroll = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
    gtk_scrolled_window_set_policy(audio_scroll, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(GTK_WIDGET(audio_scroll), TRUE);
    gtk_box_append(audio_page, GTK_WIDGET(audio_scroll));
    GtkBox *audio = GTK_BOX(gtk_box_new(GTK_ORIENTATION_VERTICAL, 14));
    gtk_scrolled_window_set_child(audio_scroll, GTK_WIDGET(audio));
    GtkLabel *volume_label = label(audio, "Playback volume");
    GtkWidget *volume = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 0, 100, 1);
    app->volume = GTK_RANGE(volume);
    gtk_range_set_value(app->volume, 100);
    gtk_scale_set_draw_value(GTK_SCALE(volume), TRUE);
    gtk_scale_set_value_pos(GTK_SCALE(volume), GTK_POS_RIGHT);
    gtk_scale_set_format_value_func(GTK_SCALE(volume), format_volume, NULL, NULL);
    gtk_widget_set_size_request(volume, -1, 48);
    gtk_accessible_update_relation(GTK_ACCESSIBLE(volume), GTK_ACCESSIBLE_RELATION_LABELLED_BY,
                                   volume_label, NULL, -1);
    gtk_box_append(audio, volume);
    audio_section(audio, app, AUDIO_BUILTIN, "Built-in audio");
    gtk_box_append(audio, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    audio_section(audio, app, AUDIO_WIRED, "3.5 mm jack");
    audio_controls(app);
    app->audio_loop = pa_glib_mainloop_new(NULL);
    audio_connect(app);

    GtkBox *display = page(stack, "display", "Display");
    app->color_name = label(display, colors[0].name);
    app->swatch = gtk_drawing_area_new();
    gtk_widget_set_vexpand(app->swatch, TRUE);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(app->swatch), draw_color, app, NULL);
    gtk_box_append(display, app->swatch);
    GtkBox *display_controls = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8));
    gtk_box_set_homogeneous(display_controls, TRUE);
    gtk_box_append(display, GTK_WIDGET(display_controls));
    button(display_controls, "Next color", G_CALLBACK(next_color), app);
    const char *brightness_labels[] = { "10%", "50%", "100%" };
    const guint brightness_levels[] = { 205, 1024, 2047 };
    for (guint i = 0; i < G_N_ELEMENTS(brightness_labels); i++) {
        GtkButton *control = button(display_controls, brightness_labels[i], G_CALLBACK(set_brightness), app);
        g_object_set_data(G_OBJECT(control), "level", GUINT_TO_POINTER(brightness_levels[i]));
        g_autofree char *name = g_strdup_printf("%s brightness", brightness_labels[i]);
        gtk_accessible_update_property(GTK_ACCESSIBLE(control), GTK_ACCESSIBLE_PROPERTY_LABEL, name, -1);
    }
    app->brightness = label(display, "");

    GtkBox *cameras = page(stack, "cameras", "Cameras");
    CameraTest *camera = &app->camera;
    camera->status = label(cameras, "Choose a camera to start the preview.");
    camera->preview = GTK_PICTURE(gtk_picture_new());
    gtk_picture_set_content_fit(camera->preview, GTK_CONTENT_FIT_CONTAIN);
    gtk_picture_set_can_shrink(camera->preview, TRUE);
    gtk_picture_set_alternative_text(camera->preview, "Live camera preview");
    gtk_widget_set_vexpand(GTK_WIDGET(camera->preview), TRUE);
    gtk_box_append(cameras, GTK_WIDGET(camera->preview));
    GtkBox *camera_controls = GTK_BOX(gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8));
    gtk_box_set_homogeneous(camera_controls, TRUE);
    gtk_box_append(cameras, GTK_WIDGET(camera_controls));
    GtkButton *front = button(camera_controls, "Front camera", G_CALLBACK(camera_start), app);
    GtkButton *rear = button(camera_controls, "Rear camera", G_CALLBACK(camera_start), app);
    g_object_set_data(G_OBJECT(front), "location", "CameraLocationFront");
    g_object_set_data(G_OBJECT(rear), "location", "CameraLocationBack");
    camera->stop = GTK_WIDGET(button(camera_controls, "Stop preview", G_CALLBACK(camera_unmap), app));
    gtk_widget_set_sensitive(camera->stop, FALSE);
    g_signal_connect(cameras, "unmap", G_CALLBACK(camera_unmap), app);

    GtkBox *light_page = page(stack, "light", "Light");
    label(light_page, "Cover the front camera or point it toward a light. Readings update about every 10 seconds.");
    app->light.value = label(light_page, "Ready.");
    gtk_widget_add_css_class(GTK_WIDGET(app->light.value), "title-1");
    gtk_widget_set_vexpand(GTK_WIDGET(app->light.value), TRUE);
    app->light.button = button(light_page, "Start light test", G_CALLBACK(light_toggle), app);
    g_signal_connect(light_page, "unmap", G_CALLBACK(light_unmap), app);

    GtkBox *motion_page = page(stack, "motion", "Motion");
    Motion *motion = &app->motion;
    motion->page = GTK_WIDGET(motion_page);
    g_object_add_weak_pointer(G_OBJECT(motion->page), (gpointer *)&motion->page);
    g_signal_connect(motion_page, "unmap", G_CALLBACK(motion_unmap), motion);
    label(motion_page, "Last 10 seconds, ±20 m/s² per axis");
    for (guint axis = 0; axis < 3; axis++) {
        char name[] = { "XYZ"[axis], 0 };
        motion->values[axis] = label(motion_page, name);
        GtkWidget *plot = gtk_drawing_area_new();
        motion->plots[axis] = plot;
        g_object_set_data(G_OBJECT(plot), "axis", GUINT_TO_POINTER(axis));
        gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(plot), 48);
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(plot), draw_motion, motion, NULL);
        gtk_accessible_update_relation(GTK_ACCESSIBLE(plot), GTK_ACCESSIBLE_RELATION_LABELLED_BY,
                                       motion->values[axis], NULL, -1);
        gtk_widget_set_vexpand(plot, TRUE);
        gtk_box_append(motion_page, plot);
    }
    motion->status = label(motion_page, "Ready.");
    motion->button = button(motion_page, "Start accelerometer test", G_CALLBACK(motion_toggle), app);

    GtkBox *device = page(stack, "device", "Device");
    label(device, "Press a volume or power button, or connect a keyboard. This shows the key events that reach the app.");
    app->keys = label(device, "Key test ready.");
    button(device, "Start key test", G_CALLBACK(start_keys), app);
    gtk_box_append(device, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    CoverTest *cover = &app->cover;
    cover->state = label(device, "");
    gtk_widget_add_css_class(GTK_WIDGET(cover->state), "title-3");
    cover->status = label(device, "");
    cover->button = button(device, "Start cover test", G_CALLBACK(cover_toggle), app);
    cover->proxy = g_dbus_proxy_new_for_bus_sync(G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_GET_INVALIDATED_PROPERTIES,
        NULL, "org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager", NULL, NULL);
    if (cover->proxy) {
        g_signal_connect(cover->proxy, "g-properties-changed", G_CALLBACK(cover_properties), cover);
        g_signal_connect(cover->proxy, "notify::g-name-owner", G_CALLBACK(cover_service_changed), cover);
    }
    g_signal_connect(device, "unmap", G_CALLBACK(cover_unmap), app);
    cover_stop(cover);
    cover_update(cover);
    gtk_box_append(device, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    app->status = label(device, "");
    app->battery = watch_status("org.freedesktop.UPower", "/org/freedesktop/UPower/devices/DisplayDevice",
                                "org.freedesktop.UPower.Device", app);
    app->bluetooth = watch_status("org.bluez", "/org/bluez/hci0", "org.bluez.Adapter1", app);
    g_signal_connect(g_network_monitor_get_default(), "notify::connectivity", G_CALLBACK(network_changed), app);
    update_status(app);
    button(device, "Refresh status", G_CALLBACK(refresh_status), app);

    GtkBox *bluetooth = page(stack, "bluetooth", "Bluetooth");
    BleTest *ble = &app->ble;
    ble->status = label(bluetooth, "Start a scan to find nearby BLE devices.");
    GtkScrolledWindow *ble_scroll = GTK_SCROLLED_WINDOW(gtk_scrolled_window_new());
    gtk_scrolled_window_set_policy(ble_scroll, GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(GTK_WIDGET(ble_scroll), TRUE);
    gtk_box_append(bluetooth, GTK_WIDGET(ble_scroll));
    ble->results = GTK_LIST_BOX(gtk_list_box_new());
    gtk_list_box_set_selection_mode(ble->results, GTK_SELECTION_NONE);
    gtk_list_box_set_show_separators(ble->results, TRUE);
    gtk_scrolled_window_set_child(ble_scroll, GTK_WIDGET(ble->results));
    ble->button = button(bluetooth, "Start BLE scan", G_CALLBACK(ble_toggle), app);
    g_signal_connect(bluetooth, "unmap", G_CALLBACK(ble_unmap), app);

    GtkEventController *keyboard = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(keyboard, GTK_PHASE_CAPTURE);
    g_signal_connect(keyboard, "key-pressed", G_CALLBACK(key_pressed), app);
    gtk_widget_add_controller(GTK_WIDGET(window), keyboard);

    GtkWidget *navigation = gtk_stack_switcher_new();
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(navigation), stack);
    gtk_widget_set_size_request(navigation, -1, 60);
    gtk_box_append(root, navigation);

    gtk_window_fullscreen(window);
    gtk_window_present(window);
}

int main(int argc, char **argv)
{
    gst_init(NULL, NULL);
    App app = { .cover.inhibitor = -1 };
    app.ble.rows = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    app.touches = g_hash_table_new_full(g_direct_hash, g_direct_equal, NULL, g_free);
    app.scratch = g_dir_make_tmp("xun-peripherals-XXXXXX", NULL);
    if (app.scratch) {
        app.audio_tests[AUDIO_BUILTIN].recording = g_build_filename(app.scratch, "internal.wav", NULL);
        app.audio_tests[AUDIO_WIRED].recording = g_build_filename(app.scratch, "headset.wav", NULL);
    }

    g_autoptr(GtkApplication) application = gtk_application_new(
        "ke.oa.xun.Peripherals", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(application, "activate", G_CALLBACK(activate), &app);
    int status = g_application_run(G_APPLICATION(application), argc, argv);

    if (app.record_timer)
        g_source_remove(app.record_timer);
    if (app.audio) {
        g_subprocess_force_exit(app.audio);
        g_subprocess_wait(app.audio, NULL, NULL);
        g_object_unref(app.audio);
    }
    g_clear_handle_id(&app.route_refresh, g_source_remove);
    g_clear_handle_id(&app.route_reconnect, g_source_remove);
    if (app.audio_context) {
        pa_context_set_state_callback(app.audio_context, NULL, NULL);
        pa_context_disconnect(app.audio_context);
        pa_context_unref(app.audio_context);
        pa_glib_mainloop_free(app.audio_loop);
    }
    for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
        if (app.audio_tests[route].recording)
            g_unlink(app.audio_tests[route].recording);
        g_free(app.audio_tests[route].recording);
    }
    if (app.scratch)
        g_rmdir(app.scratch);
    g_free(app.scratch);
    g_hash_table_unref(app.touches);
    g_clear_object(&app.battery);
    g_clear_object(&app.bluetooth);
    g_clear_object(&app.light.proxy);
    g_clear_fd(&app.cover.inhibitor, NULL);
    g_clear_object(&app.cover.proxy);
    ble_disconnect(&app.ble);
    g_hash_table_unref(app.ble.rows);
    return status;
}
