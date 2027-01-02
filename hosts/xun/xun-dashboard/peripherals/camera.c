#include "hardware.h"
#include <gio/gio.h>
#include <gst/app/gstappsink.h>
#include <gst/video/video.h>

typedef struct {
    GstElement *pipeline;
    GstAppSink *sink;
    guint timer;
    gint64 last_frame;
    gint64 last_report;
    guint64 rendered;
} CameraTest;

static CameraTest device;

static void camera_stop(CameraTest *camera)
{
    g_clear_handle_id(&camera->timer, g_source_remove);
    if (camera->pipeline)
        gst_element_set_state(camera->pipeline, GST_STATE_NULL);
    gst_clear_object(&camera->sink);
    gst_clear_object(&camera->pipeline);
    report_frame(NULL, 0, 0, 0);
    report_enabled("stopCamera", FALSE);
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
        report_text("camera", error ? error->message : "The camera stopped delivering frames.");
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
        report_frame(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0), width, height, stride);
        camera->last_frame = now;
    }
    gst_video_frame_unmap(&frame);

    if (now - camera->last_report >= G_USEC_PER_SEC) {
        g_autoptr(GstStructure) stats = gst_base_sink_get_stats(GST_BASE_SINK(camera->sink));
        guint64 rendered = 0;
        gst_structure_get_uint64(stats, "rendered", &rendered);
        double fps = (rendered - camera->rendered) * (double)G_USEC_PER_SEC / (now - camera->last_report);
        g_autofree char *text = g_strdup_printf("%d × %d   %.1f fps", width, height, fps);
        report_text("camera", text);
        camera->rendered = rendered;
        camera->last_report = now;
    }
    return G_SOURCE_CONTINUE;
}

void camera_start(int rear)
{
    CameraTest *camera = &device;
    camera_stop(camera);
    g_autoptr(GstDeviceProvider) provider = gst_device_provider_factory_get_by_name("libcameraprovider");
    GList *devices = provider ? gst_device_provider_get_devices(provider) : NULL;
    GstElement *source = NULL;
    for (GList *item = devices; item; item = item->next) {
        GstDevice *device = item->data;
        g_autoptr(GstStructure) properties = gst_device_get_properties(device);
        const char *position = properties ? gst_structure_get_string(properties, "api.libcamera.Location") : NULL;
        if (g_strcmp0(position, rear ? "CameraLocationBack" : "CameraLocationFront") == 0) {
            source = gst_device_create_element(device, NULL);
            break;
        }
    }
    g_list_free_full(devices, gst_object_unref);
    if (!source) {
        report_text("camera", provider ? "This camera is unavailable." : "The libcamera plugin is unavailable.");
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
        report_text("camera", "Could not connect the camera to the preview.");
        return;
    }
    camera->last_report = camera->last_frame = g_get_monotonic_time();
    camera->rendered = 0;
    report_text("camera", "Starting camera…");
    report_enabled("stopCamera", TRUE);
    gst_element_set_state(camera->pipeline, GST_STATE_PLAYING);
    camera->timer = g_timeout_add(33, camera_update, camera);
}

void camera_end(void)
{
    camera_stop(&device);
    report_text("camera", "Choose a camera to start the preview.");
}
