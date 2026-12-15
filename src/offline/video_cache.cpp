#include "video_cache.h"

#include <array>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <sys/resource.h>
#include <sys/sysinfo.h>
#include <unistd.h>

#include "clock.h"
#include "platform/file_identity.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/pixdesc.h>
}

namespace offline {
namespace {
struct Decode {
    AVFormatContext *format{avformat_alloc_context()};
    AVCodecContext *codec{};
    AVFrame *frame{av_frame_alloc()};
    AVPacket *packet{av_packet_alloc()};
    const std::atomic<bool> &cancelled;
    std::int64_t deadline_ns{};
    Decode(const std::atomic<bool> &cancel, std::int64_t deadline) : cancelled{cancel}, deadline_ns{deadline} {
        if (!format || !frame || !packet) {
            av_packet_free(&packet); av_frame_free(&frame); avformat_free_context(format); format = nullptr;
            throw std::bad_alloc{};
        }
        format->interrupt_callback = {[](void *opaque) {
            const auto &self{*static_cast<Decode *>(opaque)};
            return self.cancelled.load() || monotonicNs() >= self.deadline_ns ? 1 : 0;
        }, this};
    }
    ~Decode() {
        av_packet_free(&packet);
        av_frame_free(&frame);
        avcodec_free_context(&codec);
        avformat_close_input(&format);
    }
    void check() const {
        if (cancelled.load()) { throw std::runtime_error("Preparation cancelled"); }
        if (monotonicNs() >= deadline_ns) { throw std::runtime_error("Preparation timeout"); }
    }
};
std::string pixelIdentity(const cv::Mat &gray) {
    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned size{};
    if (EVP_Digest(gray.data, gray.total(), digest.data(), &size, EVP_sha256(), nullptr) != 1) {
        throw std::runtime_error("Pixel SHA-256 failed");
    }
    std::ostringstream result{};
    result << std::hex << std::setfill('0');
    for (unsigned i{}; i < size; ++i) { result << std::setw(2) << unsigned{digest[i]}; }
    return result.str();
}
std::uint64_t residentBytes() {
    std::ifstream input{"/proc/self/statm"};
    std::uint64_t total{}, resident{};
    input >> total >> resident;
    return resident * static_cast<std::uint64_t>(::sysconf(_SC_PAGESIZE));
}
} // namespace

VideoCache prepareVideo(const std::filesystem::path &path, std::int64_t offset_ns,
                        std::int64_t deadline_ns, const std::atomic<bool> &cancelled,
                        const std::function<cv::Mat(int, int)> &allocator) {
    VideoCache cache{};
    const auto begin{monotonicNs()};
    cache.source_sha256 = recordingFileIdentity(path.string());
    struct sysinfo memory{};
    ::sysinfo(&memory);
    std::uint64_t available{static_cast<std::uint64_t>(memory.freeram) * memory.mem_unit};
    {
        std::ifstream information{"/proc/meminfo"};
        std::string key{}, unit{};
        std::uint64_t value{};
        while (information >> key >> value >> unit) {
            if (key == "MemAvailable:") { available = value * 1024; break; }
        }
    }
    Decode decode{cancelled, deadline_ns};
    if (avformat_open_input(&decode.format, path.c_str(), nullptr, nullptr) < 0
        || avformat_find_stream_info(decode.format, nullptr) < 0) {
        throw std::runtime_error("Cannot open video");
    }
    const int stream_index{av_find_best_stream(decode.format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0)};
    if (stream_index < 0) { throw std::runtime_error("No video stream"); }
    auto &stream{*decode.format->streams[stream_index]};
    const auto id{stream.codecpar->codec_id};
    if (id != AV_CODEC_ID_MJPEG && id != AV_CODEC_ID_H264 && id != AV_CODEC_ID_FFV1) {
        throw std::runtime_error("Offline supports eight-bit MJPEG, H.264, and FFV1");
    }
    const auto *codec{avcodec_find_decoder(id)};
    if (!codec) { throw std::runtime_error("Required FFmpeg decoder unavailable"); }
    decode.codec = avcodec_alloc_context3(codec);
    if (!decode.codec) { throw std::bad_alloc{}; }
    if (avcodec_parameters_to_context(decode.codec, stream.codecpar) < 0) {
        throw std::runtime_error("Invalid decoder parameters");
    }
    decode.codec->err_recognition = AV_EF_EXPLODE;
    if (avcodec_open2(decode.codec, codec, nullptr) < 0) { throw std::runtime_error("Cannot open decoder"); }
    cache.codec = codec->name;
    cache.time_base_num = stream.time_base.num;
    cache.time_base_den = stream.time_base.den;
    auto receive{[&] {
        while (true) {
            decode.check();
            const int status{avcodec_receive_frame(decode.codec, decode.frame)};
            if (status == AVERROR(EAGAIN) || status == AVERROR_EOF) { return; }
            if (status < 0) { throw std::runtime_error("Video decode failed"); }
            const auto &image{*decode.frame};
            const auto *format{av_pix_fmt_desc_get(static_cast<AVPixelFormat>(image.format))};
            if (!format || format->comp[0].depth != 8 || format->comp[0].plane != 0
                || format->comp[0].step != 1 || (format->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_HWACCEL
                    | AV_PIX_FMT_FLAG_PAL | AV_PIX_FMT_FLAG_BITSTREAM)) || image.linesize[0] < image.width) {
                throw std::runtime_error("Unsupported luminance pixel format");
            }
            if (cache.frames.empty()) {
                cache.width = image.width; cache.height = image.height;
                cache.pixel_format = format->name;
            }
            if (image.width != cache.width || image.height != cache.height || image.width <= 0 || image.height <= 0) {
                throw std::runtime_error("Decoded dimensions changed or are invalid");
            }
            if (image.best_effort_timestamp == AV_NOPTS_VALUE) { throw std::runtime_error("Missing presentation time"); }
            const auto ns{checkedTime(static_cast<__int128>(offset_ns)
                + presentationNs(image.best_effort_timestamp, stream.time_base.num, stream.time_base.den))};
            validateFrameTime(ns, cache.frames.empty() ? -1 : cache.frames.back().relative_ns);
            cv::Mat gray{};
            if (allocator) { gray = allocator(image.height, image.width); }
            else { gray.create(image.height, image.width, CV_8UC1); }
            if (gray.rows != image.height || gray.cols != image.width || gray.type() != CV_8UC1 || !gray.isContinuous()) {
                throw std::runtime_error("Cache allocator returned invalid storage");
            }
            for (int row{}; row < image.height; ++row) {
                std::memcpy(gray.ptr(row), image.data[0] + row * image.linesize[0], image.width);
            }
            const auto hash{pixelIdentity(gray)};
            cache.bytes += gray.total();
            cache.frames.push_back({std::move(gray), image.best_effort_timestamp, ns,
                presentationNs(image.pkt_duration, stream.time_base.num, stream.time_base.den), hash});
            av_frame_unref(decode.frame);
        }
    }};
    int status{};
    while ((status = av_read_frame(decode.format, decode.packet)) >= 0) {
        decode.check();
        if (decode.packet->stream_index == stream_index) {
            if (avcodec_send_packet(decode.codec, decode.packet) < 0) { throw std::runtime_error("Invalid video packet"); }
            receive();
        }
        av_packet_unref(decode.packet);
    }
    if (status != AVERROR_EOF) { throw std::runtime_error("Video read ended without verified EOF"); }
    if (avcodec_send_packet(decode.codec, nullptr) < 0) { throw std::runtime_error("Decoder drain failed"); }
    receive();
    if (cache.frames.empty()) { throw std::runtime_error("Video has no frames"); }
    const auto &last{cache.frames.back()};
    if (last.duration_ns > 0) {
        cache.ending_ns = checkedTime(static_cast<__int128>(last.relative_ns) + last.duration_ns);
    } else if (stream.duration != AV_NOPTS_VALUE) {
        cache.ending_ns = checkedTime(static_cast<__int128>(offset_ns)
            + presentationNs(checkedTime(static_cast<__int128>(stream.duration)
                + (stream.start_time == AV_NOPTS_VALUE ? 0 : stream.start_time)),
                stream.time_base.num, stream.time_base.den));
    }
    if (cache.ending_ns <= last.relative_ns) { throw std::runtime_error("Unverified final frame ending boundary"); }
    if (recordingFileIdentity(path.string()) != cache.source_sha256) {
        throw std::runtime_error("Video changed during preparation");
    }
    struct rusage usage{};
    ::getrusage(RUSAGE_SELF, &usage);
    cache.preparation = Json{{"schema_version", 1}, {"complete", true}, {"begin_ns", begin},
        {"end_ns", monotonicNs()}, {"cached_frames", cache.frames.size()}, {"cached_bytes", cache.bytes},
        {"resident_bytes", residentBytes()}, {"peak_resident_bytes", usage.ru_maxrss * 1024},
        {"available_memory_before_bytes", available}, {"decoder_eof_verified", true}, {"ending_ns", cache.ending_ns}};
    return cache;
}
} // namespace offline
