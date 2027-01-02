#include "hardware.h"
#include <gio/gio.h>
#include <gst/gst.h>

static GMainLoop *loop;

void hardware_stop(void)
{
    g_main_loop_quit(loop);
}

void hardware_run(void)
{
    loop = g_main_loop_new(NULL, FALSE);
    gst_init(NULL, NULL);
    audio_init();
    system_init();
    cover_init();
    g_main_loop_run(loop);
    light_end();
    motion_end();
    camera_end();
    ble_end();
    cover_end();
    audio_shutdown();
    g_main_loop_unref(loop);
}
