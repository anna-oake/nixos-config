#include "LinuxPlayback.h"
#include <QUrl>
#include <gst/video/video.h>
#include <cstring>

namespace {
// A freshly opened RTSP route can start inside a group of pictures. Keep
// predicted frames out of the decoder until it has a reference picture.
GstPadProbeReturn waitForKeyframe(GstPad *, GstPadProbeInfo *info, gpointer)
{
    auto *buffer = GST_PAD_PROBE_INFO_BUFFER(info);
    if (GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)
        || GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_CORRUPTED))
        return GST_PAD_PROBE_DROP;
    return GST_PAD_PROBE_REMOVE;
}
}

LinuxPlayback::LinuxPlayback(QObject *parent) : QObject(parent)
{
    gst_init(nullptr, nullptr);
}
LinuxPlayback::~LinuxPlayback() { stop(); }

void LinuxPlayback::stop()
{
    if (pipeline) {
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_clear_object(&volume);
        gst_clear_object(&pipeline);
    }
    QMutexLocker lock(&mutex);
    pending = {};
}

void LinuxPlayback::setMuted(bool value)
{
    muted = value;
    if (volume) g_object_set(volume, "mute", gboolean(value), nullptr);
}

bool LinuxPlayback::start(const QUrl &url, const QString &codec, bool audio)
{
    stop();
    QByteArray spec = "rtspsrc name=cam protocols=tcp latency=80 drop-on-latency=true "
                      "cam. ! application/x-rtp,media=video ! queue ! ";
    if (codec == "h264")
        spec += "rtph264depay request-keyframe=true wait-for-keyframe=true ! video/x-h264,alignment=au ! "
                "h264parse name=parser ! video/x-h264,alignment=au ! "
                "avdec_h264 output-corrupt=false discard-corrupted-frames=true";
    else if (codec == "h265" || codec == "hevc")
        spec += "rtph265depay request-keyframe=true wait-for-keyframe=true ! video/x-h265,alignment=au ! "
                "h265parse name=parser ! video/x-h265,alignment=au ! "
                "avdec_h265 output-corrupt=false discard-corrupted-frames=true";
    else
        spec += "decodebin force-sw-decoders=true";
    spec += " ! videoconvert ! video/x-raw,format=I420";
    spec += " ! appsink name=frames sync=false max-buffers=1 drop=true";
    if (audio)
        spec += " cam. ! application/x-rtp,media=audio ! queue ! decodebin ! audioconvert ! "
                "audioresample ! volume name=gain ! pulsesink";
    GError *error = nullptr;
    pipeline = gst_parse_launch(spec.constData(), &error);
    if (error || !pipeline) {
        g_clear_error(&error);
        stop();
        return false;
    }
    if (auto *parser = gst_bin_get_by_name(GST_BIN(pipeline), "parser")) {
        auto *pad = gst_element_get_static_pad(parser, "src");
        gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, waitForKeyframe, nullptr, nullptr);
        gst_object_unref(pad);
        gst_object_unref(parser);
    }
    auto *source = gst_bin_get_by_name(GST_BIN(pipeline), "cam");
    g_object_set(source, "location", url.toEncoded().constData(), nullptr);
    gst_object_unref(source);
    volume = gst_bin_get_by_name(GST_BIN(pipeline), "gain");
    setMuted(muted);
    auto *frames = gst_bin_get_by_name(GST_BIN(pipeline), "frames");
    GstAppSinkCallbacks callbacks{};
    callbacks.new_sample = [](GstAppSink *s, gpointer p) {
        return static_cast<LinuxPlayback *>(p)->receive(s);
    };
    gst_app_sink_set_callbacks(GST_APP_SINK(frames), &callbacks, this, nullptr);
    gst_object_unref(frames);
    auto *bus = gst_element_get_bus(pipeline);
    gst_bus_set_sync_handler(bus, [](GstBus *origin, GstMessage *msg, gpointer ptr) {
        auto *self = static_cast<LinuxPlayback *>(ptr);
        if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR || GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
            auto owner = std::shared_ptr<GstBus>(GST_BUS(gst_object_ref(origin)), [](GstBus *b){gst_object_unref(b);});
            QMetaObject::invokeMethod(self, [self, owner] {
                if (!self->pipeline) return;
                auto *current = gst_element_get_bus(self->pipeline);
                const bool active = current == owner.get();
                gst_object_unref(current);
                if (active && self->failed) self->failed();
            }, Qt::QueuedConnection);
        }
        gst_message_unref(msg);
        return GST_BUS_DROP;
    }, this, nullptr);
    gst_object_unref(bus);
    return gst_element_set_state(pipeline, GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE;
}

GstFlowReturn LinuxPlayback::receive(GstAppSink *source)
{
    auto sample = std::unique_ptr<GstSample, decltype(&gst_sample_unref)>(
        gst_app_sink_pull_sample(source), gst_sample_unref);
    if (!sample) return GST_FLOW_EOS;
    GstVideoInfo info;
    GstVideoFrame raw;
    auto *buffer = gst_sample_get_buffer(sample.get());
    if (GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_CORRUPTED)
        || GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DECODE_ONLY)) return GST_FLOW_OK;
    if (!gst_video_info_from_caps(&info, gst_sample_get_caps(sample.get())) ||
        !gst_video_frame_map(&raw, &info, buffer, GST_MAP_READ)) return GST_FLOW_ERROR;
    QVideoFrame frame(QVideoFrameFormat(QSize(info.width, info.height),
        QVideoFrameFormat::Format_YUV420P));
    if (!frame.map(QVideoFrame::WriteOnly)) {
        gst_video_frame_unmap(&raw);
        return GST_FLOW_ERROR;
    }
    for (int plane = 0; plane < frame.planeCount(); ++plane) {
        const auto *src = static_cast<const uchar *>(GST_VIDEO_FRAME_PLANE_DATA(&raw, plane));
        auto *dst = frame.bits(plane);
        const int rows = plane ? (info.height + 1) / 2 : info.height;
        const int width = plane ? (info.width + 1) / 2 : info.width;
        for (int y = 0; y < rows; ++y) {
            memcpy(dst, src, width);
            src += GST_VIDEO_FRAME_PLANE_STRIDE(&raw, plane);
            dst += frame.bytesPerLine(plane);
        }
    }
    frame.unmap();
    gst_video_frame_unmap(&raw);
    if (GST_BUFFER_PTS_IS_VALID(buffer)) frame.setStartTime(GST_BUFFER_PTS(buffer) / 1000);
    QMutexLocker lock(&mutex);
    pending = std::move(frame);
    if (!posted) {
        posted = true;
        QMetaObject::invokeMethod(this, [this] {
            QMutexLocker guard(&mutex);
            auto frame = std::exchange(pending, {});
            posted = false;
            guard.unlock();
            if (sink && frame.isValid()) sink->setVideoFrame(frame);
        }, Qt::QueuedConnection);
    }
    return GST_FLOW_OK;
}
