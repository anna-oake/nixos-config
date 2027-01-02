#include "hardware.h"
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>
#include <signal.h>

typedef enum { AUDIO_BUILTIN, AUDIO_WIRED, AUDIO_ROUTE_COUNT } AudioRoute;
typedef enum { AUDIO_LEFT, AUDIO_RIGHT, AUDIO_RECORD, AUDIO_PLAYBACK, AUDIO_ACTION_COUNT } AudioAction;

typedef struct {
    const char *buttons[AUDIO_ACTION_COUNT];
    const char *status;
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
    AudioTest audio_tests[AUDIO_ROUTE_COUNT];
    int volume;
    const char *jack_status;
    pa_glib_mainloop *audio_loop;
    pa_context *audio_context;
    gboolean output_scan[AUDIO_ROUTE_COUNT], input_scan[AUDIO_ROUTE_COUNT];
    int headphone_jack, mic_jack;
    guint route_refresh, route_reconnect;
    GSubprocess *audio;
    guint record_timer;
    char *scratch;

} Audio;

static Audio audio;
#define RECORD_SAMPLES 192000

static void audio_controls(Audio *audio_state)
{
    for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
        AudioTest *test = &audio_state->audio_tests[route];
        gboolean output = !audio_state->audio && test->outputs_ready &&
            (route == AUDIO_BUILTIN || audio_state->headphone_jack == PA_PORT_AVAILABLE_YES);
        gboolean input = !audio_state->audio && test->inputs_ready && test->recording &&
            (route == AUDIO_BUILTIN || audio_state->mic_jack == PA_PORT_AVAILABLE_YES);
        report_enabled(test->buttons[AUDIO_LEFT], output);
        report_enabled(test->buttons[AUDIO_RIGHT], output);
        report_enabled(test->buttons[AUDIO_RECORD], input);
        report_enabled(test->buttons[AUDIO_PLAYBACK], output && test->recorded);
    }
    report_enabled("volume", !audio_state->audio);

    const char *status = "Jack status unavailable.";
    if (audio_state->headphone_jack == PA_PORT_AVAILABLE_NO)
        status = "No headphones plugged in.";
    else if (audio_state->headphone_jack == PA_PORT_AVAILABLE_YES) {
        AudioTest *wired = &audio_state->audio_tests[AUDIO_WIRED];
        if (!wired->outputs_ready)
            status = "Headphones detected. Waiting for the wired audio output.";
        else if (audio_state->mic_jack == PA_PORT_AVAILABLE_YES)
            status = wired->inputs_ready ? "Headphones and headset mic detected." :
                "Headphones and headset mic detected. Waiting for the mic route.";
        else
            status = "Headphones detected. No headset mic detected.";
    }
    report_text(audio_state->jack_status, status);
}

static void audio_ports(pa_context *context, const pa_card_info *card, int eol, void *data)
{
    (void)context;
    Audio *audio_state = data;
    if (eol > 0)
        return;
    audio_state->headphone_jack = audio_state->mic_jack = PA_PORT_AVAILABLE_UNKNOWN;
    for (guint i = 0; card && i < card->n_ports; i++) {
        const pa_card_port_info *port = card->ports[i];
        if (g_str_equal(port->name, "[Out] Headphones"))
            audio_state->headphone_jack = port->available;
        else if (g_str_equal(port->name, "[In] HeadsetMic"))
            audio_state->mic_jack = port->available;
    }
    audio_controls(audio_state);
}

static void audio_sinks(pa_context *context, const pa_sink_info *sink, int eol, void *data)
{
    (void)context;
    Audio *audio_state = data;
    for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
        if (sink && g_str_equal(sink->name, audio_outputs[route]))
            audio_state->output_scan[route] = TRUE;
        if (eol) {
            audio_state->audio_tests[route].outputs_ready = eol > 0 && audio_state->output_scan[route];
            audio_state->output_scan[route] = FALSE;
        }
    }
    if (eol)
        audio_controls(audio_state);
}

static void audio_sources(pa_context *context, const pa_source_info *source, int eol, void *data)
{
    (void)context;
    Audio *audio_state = data;
    for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
        if (source && g_str_equal(source->name, audio_inputs[route]))
            audio_state->input_scan[route] = TRUE;
        if (eol) {
            audio_state->audio_tests[route].inputs_ready = eol > 0 && audio_state->input_scan[route];
            audio_state->input_scan[route] = FALSE;
        }
    }
    if (eol)
        audio_controls(audio_state);
}

static gboolean audio_refresh(gpointer data)
{
    Audio *audio_state = data;
    audio_state->route_refresh = 0;
    if (pa_context_get_state(audio_state->audio_context) != PA_CONTEXT_READY)
        return G_SOURCE_REMOVE;
    pa_operation *ops[] = {
        pa_context_get_card_info_by_name(audio_state->audio_context, "alsa_card.platform-sound", audio_ports, audio_state),
        pa_context_get_sink_info_list(audio_state->audio_context, audio_sinks, audio_state),
        pa_context_get_source_info_list(audio_state->audio_context, audio_sources, audio_state),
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
    Audio *audio_state = data;
    if (!audio_state->route_refresh)
        audio_state->route_refresh = g_timeout_add(150, audio_refresh, audio_state);
}

static gboolean audio_connect(gpointer data);

static void audio_connected(pa_context *context, void *data)
{
    Audio *audio_state = data;
    pa_context_state_t state = pa_context_get_state(context);
    if (state == PA_CONTEXT_READY) {
        pa_context_set_subscribe_callback(context, audio_changed, audio_state);
        pa_operation *sub = pa_context_subscribe(context,
            PA_SUBSCRIPTION_MASK_CARD | PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SOURCE, NULL, NULL);
        if (sub)
            pa_operation_unref(sub);
        audio_refresh(audio_state);
    } else if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
        audio_state->headphone_jack = audio_state->mic_jack = PA_PORT_AVAILABLE_UNKNOWN;
        for (guint route = 0; route < AUDIO_ROUTE_COUNT; route++) {
            audio_state->audio_tests[route].outputs_ready = FALSE;
            audio_state->audio_tests[route].inputs_ready = FALSE;
        }
        audio_controls(audio_state);
        if (!audio_state->route_reconnect)
            audio_state->route_reconnect = g_timeout_add_seconds(2, audio_connect, audio_state);
    }
}

static gboolean audio_connect(gpointer data)
{
    Audio *audio_state = data;
    audio_state->route_reconnect = 0;
    if (audio_state->audio_context)
        pa_context_unref(audio_state->audio_context);
    audio_state->audio_context = pa_context_new(pa_glib_mainloop_get_api(audio_state->audio_loop), "Xun peripheral tests");
    pa_context_set_state_callback(audio_state->audio_context, audio_connected, audio_state);
    if (pa_context_connect(audio_state->audio_context, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) < 0 &&
        !audio_state->route_reconnect)
        audio_state->route_reconnect = g_timeout_add_seconds(2, audio_connect, audio_state);
    return G_SOURCE_REMOVE;
}

static gboolean stop_recording(gpointer data)
{
    Audio *audio_state = data;
    audio_state->record_timer = 0;
    g_subprocess_send_signal(audio_state->audio, SIGINT);
    return G_SOURCE_REMOVE;
}

static void audio_done(GObject *object, GAsyncResult *result, gpointer data)
{
    Audio *audio_state = data;
    GSubprocess *process = G_SUBPROCESS(object);
    AudioTest *test = g_object_get_data(object, "audio-test");
    g_autoptr(GError) error = NULL;
    g_autofree char *stderr_text = NULL;
    gboolean recording = GPOINTER_TO_INT(g_object_get_data(object, "recording"));
    if (audio_state->record_timer)
        g_clear_handle_id(&audio_state->record_timer, g_source_remove);

    gboolean communicated = g_subprocess_communicate_utf8_finish(
        process, result, NULL, &stderr_text, &error);
    GStatBuf info;
    /* pw-record exits nonzero even after saving all requested samples. */
    if (recording && communicated && g_stat(test->recording, &info) == 0 &&
        info.st_size >= 44 + RECORD_SAMPLES * 2) {
        test->recorded = TRUE;
        report_text(test->status, "Recording ready. Tap Play recording.");
    } else if (!recording && communicated && g_subprocess_get_successful(process)) {
        report_text(test->status, "Playback finished.");
    } else {
        const char *detail = error ? error->message : stderr_text;
        if (recording && (!detail || !*detail))
            detail = "The microphone did not deliver four seconds of audio.";
        g_autofree char *message = g_strdup_printf("%s failed%s%s", recording ? "Recording" : "Playback",
                                                  detail && *detail ? " · " : "", detail ? detail : "");
        report_text(test->status, message);
    }
    g_clear_object(&audio_state->audio);
    audio_controls(audio_state);
}

static void audio_action(Audio *audio_state, AudioRoute route, AudioAction action)
{
    if (audio_state->audio)
        return;
    AudioTest *test = &audio_state->audio_tests[route];
    gboolean recording = action == AUDIO_RECORD;
    if (recording ? (!test->inputs_ready || (route == AUDIO_WIRED && audio_state->mic_jack != PA_PORT_AVAILABLE_YES))
                  : (!test->outputs_ready || (route == AUDIO_WIRED && audio_state->headphone_jack != PA_PORT_AVAILABLE_YES)
                     || (action == AUDIO_PLAYBACK && !test->recorded)))
        return;
    const char *file = action == AUDIO_LEFT ? DASHBOARD_DATA_DIR "/left.wav" :
        action == AUDIO_RIGHT ? DASHBOARD_DATA_DIR "/right.wav" : test->recording;
    if (!file) {
        report_text(test->status, "Could not create a temporary recording directory.");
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
    g_ascii_formatd(level, sizeof(level), "%.2f", audio_state->volume / 100.0);
    const char *play[] = { PIPEWIRE_BIN "/pw-play", "--target", audio_outputs[route],
        "--properties", strict_target, "--volume", level, file, NULL };
    if (recording) {
        test->recorded = FALSE;
        g_unlink(test->recording);
    }
    audio_state->audio = g_subprocess_newv(recording ? record : play, G_SUBPROCESS_FLAGS_STDERR_PIPE, &error);
    if (!audio_state->audio) {
        report_text(test->status, error->message);
        audio_controls(audio_state);
        return;
    }
    g_object_set_data(G_OBJECT(audio_state->audio), "recording", GINT_TO_POINTER(recording));
    g_object_set_data(G_OBJECT(audio_state->audio), "audio-test", test);
    audio_state->record_timer = g_timeout_add_seconds(8, stop_recording, audio_state);
    audio_controls(audio_state);
    report_text(test->status, recording ? "Recording for four seconds…" : "Playing…");
    g_subprocess_communicate_utf8_async(audio_state->audio, NULL, NULL, audio_done, audio_state);
}

void audio_set_volume(int volume)
{
    audio.volume = CLAMP(volume, 0, 100);
}

void audio_test(int route, int action)
{
    if (route >= 0 && route < AUDIO_ROUTE_COUNT && action >= 0 && action < AUDIO_ACTION_COUNT)
        audio_action(&audio, route, action);
}

void audio_init(void)
{
    Audio *audio_state = &audio;
    audio_state->audio_tests[0] = (AudioTest){.buttons = {"left0","right0","record0","play0"}, .status = "audio0"};
    audio_state->audio_tests[1] = (AudioTest){.buttons = {"left1","right1","record1","play1"}, .status = "audio1"};
    audio_state->jack_status = "jack";
    audio_state->volume = 100;
    audio_state->scratch = g_dir_make_tmp("xun-dashboard-XXXXXX", NULL);
    if (audio_state->scratch) {
        audio_state->audio_tests[0].recording = g_build_filename(audio_state->scratch, "internal.wav", NULL);
        audio_state->audio_tests[1].recording = g_build_filename(audio_state->scratch, "headset.wav", NULL);
    }
    audio_state->audio_loop = pa_glib_mainloop_new(NULL);
    audio_controls(audio_state);
    audio_connect(audio_state);
}

void audio_shutdown(void)
{
    Audio *audio_state = &audio;
    g_clear_handle_id(&audio_state->record_timer, g_source_remove);
    g_clear_handle_id(&audio_state->route_refresh, g_source_remove);
    g_clear_handle_id(&audio_state->route_reconnect, g_source_remove);
    if (audio_state->audio) {
        g_subprocess_force_exit(audio_state->audio);
        g_subprocess_wait(audio_state->audio, NULL, NULL);
        g_clear_object(&audio_state->audio);
    }
    if (audio_state->audio_context) {
        pa_context_set_state_callback(audio_state->audio_context, NULL, NULL);
        pa_context_disconnect(audio_state->audio_context);
        pa_context_unref(audio_state->audio_context);
    }
    pa_glib_mainloop_free(audio_state->audio_loop);
    for (int i = 0; i < AUDIO_ROUTE_COUNT; ++i) {
        AudioTest *test = &audio_state->audio_tests[i];
        if (test->recording)
            g_unlink(test->recording);
        g_free(test->recording);
    }
    if (audio_state->scratch)
        g_rmdir(audio_state->scratch);
    g_free(audio_state->scratch);
}
