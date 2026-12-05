#include "hardware.h"
#include <gio/gio.h>
#include <libssc.h>
#include <math.h>

typedef struct {
    SSCSensorAccelerometer *sensor;
    GCancellable *discovery;
    guint watchdog;
    gboolean busy;
    gboolean requested;
    gint64 latest;
} Motion;

static Motion device;

static void motion_measurement(SSCSensorAccelerometer *sensor, float x, float y, float z, gpointer data)
{
    (void)sensor;
    Motion *motion = data;
    if (!isfinite(x) || !isfinite(y) || !isfinite(z))
        return;
    motion->latest = g_get_monotonic_time();
    report_sample(motion->latest, x, y, z);
}

static gboolean motion_check_samples(gpointer data)
{
    Motion *motion = data;
    gboolean live = motion->latest && g_get_monotonic_time() - motion->latest < 2 * G_USEC_PER_SEC;
    report_text("motion", live ? "Tilt the tablet to move the traces." : "No recent samples.");
    return G_SOURCE_CONTINUE;
}

static void motion_idle(Motion *motion, const char *status)
{
    motion->busy = FALSE;
    motion->requested = FALSE;
    g_clear_object(&motion->sensor);
    report_text("motionButton", "Start accelerometer test");
    report_enabled("motionButton", TRUE);
    report_text("motion", status);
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
        report_enabled("motionButton", FALSE);
        return;
    }
    if (!motion->sensor)
        return;

    motion->busy = TRUE;
    g_clear_handle_id(&motion->watchdog, g_source_remove);
    g_signal_handlers_disconnect_by_data(motion->sensor, motion);
    report_enabled("motionButton", FALSE);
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
    report_text("motionButton", "Stop accelerometer test");
    report_enabled("motionButton", TRUE);
    report_text("motion", "Waiting for samples…");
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

void motion_toggle(void)
{
    Motion *motion = &device;
    if (motion->busy && !motion->requested)
        return;
    if (motion->requested) {
        motion_stop(motion);
        return;
    }

    motion->busy = motion->requested = TRUE;
    motion->latest = 0;
    report_sample(0, 0, 0, 0);
    report_text("motionButton", "Cancel");
    report_text("motion", "Connecting to the accelerometer…");
    motion->discovery = g_cancellable_new();
    ssc_sensor_accelerometer_new(motion->discovery, motion_discovered, motion);
}

void motion_end(void)
{
    motion_stop(&device);
}
