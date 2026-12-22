#pragma once
#ifdef __cplusplus
extern "C" {
#endif

// The GLib worker owns all device state. The Qt bridge copies callback data
// before returning to the worker.
void hardware_run(void);
void hardware_stop(void);

void audio_init(void);
void audio_set_volume(int volume);
void audio_test(int route, int action);
void audio_shutdown(void);
void system_init(void);
void update_status(void);
void set_brightness(int level);
void camera_start(int rear);
void camera_end(void);
void motion_toggle(void);
void motion_end(void);
void light_toggle(void);
void light_end(void);
void cover_init(void);
void cover_toggle(void);
void cover_end(void);
void ble_toggle(void);
void ble_end(void);
void report_text(const char *field, const char *value);
void report_enabled(const char *field, int enabled);
void report_frame(const unsigned char *rgba, int width, int height, int stride);
void report_sample(long long timestamp, float x, float y, float z);
void report_device(const char *path, const char *description);

#ifdef __cplusplus
}
#endif
