#include "ffmpeg.hh"

#include "chrono.hh"
#include "config.hh"
#include "log.hh"
#include "screen_songs.hh"
#include "util.hh"

#include "aubio/aubio.h"

#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <cmath>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
#include <libavutil/avutil.h>
#include <libavutil/opt.h>
#include <libavutil/mathematics.h>
#include <libavutil/pixdesc.h>
#include <libavutil/error.h>
#include <libavutil/replaygain.h>
#include <libavutil/channel_layout.h>
#include <libavutil/samplefmt.h>
}

#define AUDIO_CHANNELS 2

namespace {
	std::string ffversion(unsigned ver) {
		unsigned major = ver >> 16;
		unsigned minor = (ver >> 8) & 0xFF;
		unsigned micro = ver & 0xFF;
		return fmt::format("{}.{}.{}", major, minor, micro);
	}

	/// How many threads to decode a video with. libavcodec uses only one unless told otherwise, which is too slow for e.g. 4K.
	/// Each thread adds a frame of delay and memory, and other threads need the CPU too, so there is a limit.
	int videoDecoderThreads() {
		return static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));  // hardware_concurrency() is 0 if unknown
	}

	/// Can the picture be used as it is in a VideoFrame? This is so for the usual 8-bit videos.
	bool isPlanarYuv8(AVFrame const& frame) {
		auto const* desc = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame.format));
		if (!desc || desc->nb_components != 3 || av_pix_fmt_count_planes(static_cast<AVPixelFormat>(frame.format)) != 3) return false;
		if (!(desc->flags & AV_PIX_FMT_FLAG_PLANAR) || (desc->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_HWACCEL))) return false;
		for (int i = 0; i < 3; ++i) {
			if (desc->comp[i].depth != 8 || desc->comp[i].plane != i) return false;
			if (frame.linesize[i] <= 0) return false;  // Stored upside down
		}
		return true;
	}

	/// Which standard to convert the colours of the picture with. HD videos use another one than older, smaller videos:
	/// treating them all as BT.601, as swscale does unless told otherwise, gives HD videos slightly wrong colours.
	YuvStandard yuvStandard(AVFrame const& frame) {
		switch (frame.colorspace) {
			case AVCOL_SPC_BT709: return YuvStandard::BT709;
			case AVCOL_SPC_BT470BG: case AVCOL_SPC_SMPTE170M: return YuvStandard::BT601;  // The same colours, named after PAL and NTSC
			case AVCOL_SPC_BT2020_NCL: case AVCOL_SPC_BT2020_CL: return YuvStandard::BT2020;
			default: break;
		}
		// Many files do not say. Go by the size then, as video players do: HD is BT.709, and anything up to DVD size is BT.601.
		return frame.width >= 1280 || frame.height > 576 ? YuvStandard::BT709 : YuvStandard::BT601;
	}

	/// The formats made for JPEG use the full range. Other formats are taken as limited range.
	bool isFullRange(AVPixelFormat format) {
		return format == AV_PIX_FMT_YUVJ420P || format == AV_PIX_FMT_YUVJ422P || format == AV_PIX_FMT_YUVJ444P
			|| format == AV_PIX_FMT_YUVJ440P || format == AV_PIX_FMT_YUVJ411P;
	}
}

AudioBuffer::uFvec AudioBuffer::makePreviewBuffer() {
	uFvec fvec(new_fvec(static_cast<uint_t>(m_data.size() / 2)));
	float previewVol = float(config["audio/preview_volume"].ui()) / 100.0f;
	{
		std::lock_guard<std::mutex> l(m_mutex);
		for (size_t rpos = 0, bpos = 0; rpos < m_data.size(); rpos += 2, bpos ++) {
			fvec->data[bpos] = (((da::conv_from_s16(m_data.at(rpos)) + da::conv_from_s16(m_data.at(rpos + 1))) / 2) / previewVol);
		}
	}
	return fvec;
}

bool AudioBuffer::wantMore() {
	return m_write_pos < m_read_pos + static_cast<std::int64_t>(m_data.size() / 2);
}

/// Should the input stop waiting?
bool AudioBuffer::condition() {
	return m_quit || m_seek_asked || wantMore();
}

void AudioBuffer::operator()(const std::int16_t *data, std::int64_t count, std::int64_t sample_position) {
	if (sample_position < 0) {
		SpdLogger::warn(LogSystem::FFMPEG, "Negative audio sample_position={}, frame ignored, file={}.", sample_position, m_file);
		return;
	}

	std::unique_lock<std::mutex> l(m_mutex);
	if (sample_position < m_read_pos) {
		// frame to be dropped as being before read... arrived too last or due to a seek.
		return;
	}

	m_cond.wait(l, [this]{ return  condition(); });
	if (m_quit || m_seek_asked) return;

	if (m_write_pos != sample_position) {
		SpdLogger::debug(LogSystem::FFMPEG, "Audio gap: expected={}, received={}, file={}.", m_write_pos, sample_position, m_file);
	}

	m_write_pos = sample_position;
	std::int64_t write_pos_in_ring = m_write_pos % static_cast<std::int64_t>(m_data.size());
	auto first_hunk_size = std::min(count, static_cast<std::int64_t>(m_data.size()) - write_pos_in_ring);
	std::copy(data, data + first_hunk_size, m_data.begin() + write_pos_in_ring);
	// second part is when data wrapped in the ring buffer
	std::copy(data + first_hunk_size, data + count, m_data.begin());
	m_write_pos += count;
	m_cond.notify_all();
}

bool AudioBuffer::prepare(std::int64_t pos) {
	// perform fake read to trigger any potential seek
	if (!read(nullptr, 0, pos, 1)) return true;

	std::unique_lock<std::mutex> l(m_mutex);
	// Has enough been prebuffered already and is the requested position still within buffer
	auto ring_size = static_cast<std::int64_t>(m_data.size());
	return m_write_pos > m_read_pos + ring_size / 16 && m_write_pos <= m_read_pos + ring_size;
}

// pos may be negative because upper layer may request 'extra time' before
// starting the play back. In this case, the buffer is filled of zero.
//
bool AudioBuffer::read(float* begin, std::int64_t samples, std::int64_t pos, float volume) {
	if (pos < 0) {
		std::int64_t negative_samples;
		if (samples + pos > 0) negative_samples = samples - (samples + pos);
		else negative_samples = samples;

		// put zeros to negative positions
		std::fill(begin, begin + negative_samples, 0.0f);

		if (negative_samples == samples) return true;

		// if there are remaining samples to read in positive land, do the 'normal' read
		pos = 0;
		samples -= negative_samples;
	}

	std::unique_lock<std::mutex> l(m_mutex);
	if (eof(pos + samples) || m_quit)
		return false;


	if ( m_replayGainDecibels != 0.0 )  // If Replay Gain is defined at all
	{
		// A replay gain was defined, apply the linear gain factor and the volume to the samples
		volume *= static_cast<float>(m_replayGainFactor);
	}

	// one cannot read more data than the size of buffer
	std::int64_t size = static_cast<std::int64_t>(m_data.size());
	samples = std::min(samples, size);
	if (pos >= m_read_pos + size - samples || pos < m_read_pos) {
		// in case request position is not in the current possible range, we trigger a seek
		// Note: m_write_pos is not checked on purpose: if pos is after
		// m_write_pos, zeros present in buffer will be returned
		std::fill(begin, begin + samples, 0.0f);
		m_read_pos = pos + samples;
		m_seek_asked = true;
		std::fill(m_data.begin(), m_data.end(), 0);
		m_cond.notify_all();
		return true;
	}

	for (std::int64_t s = 0; s < samples; ++s) {
		begin[s] += volume * da::conv_from_s16(m_data[static_cast<size_t>((m_read_pos + s)) % m_data.size()]);
	}

	m_read_pos = pos + samples;
	m_cond.notify_all();
	return true;
}

double AudioBuffer::duration() { return m_duration; }

AudioBuffer::AudioBuffer(fs::path const& file, unsigned rate, size_t size):
	m_data(size), m_file(file), m_sps(rate * AUDIO_CHANNELS) {
		auto ffmpeg = std::make_unique<AudioFFmpeg>(file, rate, std::ref(*this));
		m_duration = ffmpeg->duration();
		m_replayGainDecibels = ffmpeg->getReplayGainInDecibels();
		m_replayGainFactor = ffmpeg->getReplayGainVolumeFactor();
		reader_thread = std::async(std::launch::async, [this, ffmpeg = std::move(ffmpeg)] {
			auto errors = 0u;
			std::unique_lock<std::mutex> l(m_mutex);
			while (!m_quit) {
				if (m_seek_asked) {
					m_seek_asked = false;
					m_write_pos = m_read_pos;
					auto seek_pos = static_cast<double>(m_read_pos) / double(m_sps);  // m_read_pos counts interleaved samples

					UnlockGuard<decltype(l)> unlocked(l); // release lock during seek
					ffmpeg->seek(seek_pos);
					continue;
				}

				try {
					UnlockGuard<decltype(l)> unlocked(l); // release lock during possibly blocking ffmpeg stuff

					ffmpeg->handleOneFrame();
					errors = 0;
				} catch (const FFmpeg::Eof&) {
					// now we know exact eof_pos
					m_eof_pos = m_write_pos;
					// Wait here on eof: either quit is asked, either a new seek
					// was asked and return back reading frames
					m_cond.wait(l, [this]{ return m_quit || m_seek_asked; });
				} catch (const std::exception& e) {
					{
						UnlockGuard<decltype(l)> unlocked(l); // unlock while doing IOs
						SpdLogger::error(LogSystem::FFMPEG, "Error={}, reading file={}.", e.what(), m_file);
					}
					if (++errors > 2) {
						SpdLogger::error(LogSystem::FFMPEG, "Terminating due to multiple errors, file={}.", m_file);
						// Stop decoding as if at EOF instead of retrying forever; a seek may still restart it
						m_eof_pos = m_write_pos;
						m_cond.wait(l, [this]{ return m_quit || m_seek_asked; });
						errors = 0;
					}
				}
			}
		});
}

AudioBuffer::~AudioBuffer() {
	{
		std::unique_lock<std::mutex> l(m_mutex);
		m_read_pos = 0;
		m_write_pos = 0;
		std::fill(m_data.begin(), m_data.end(), 0);
		m_quit = true;
	}
	m_cond.notify_all();
	reader_thread.get();
}

static void printFFmpegInfo() {
	bool matches = LIBAVUTIL_VERSION_INT == avutil_version() &&
		LIBAVCODEC_VERSION_INT == avcodec_version() &&
		LIBAVFORMAT_VERSION_INT == avformat_version() &&
		LIBSWSCALE_VERSION_INT == swscale_version();
	if (matches) {
		SpdLogger::info(LogSystem::FFMPEG,
			"\n{5}libavutil: {0}\n"
			"{5}libavcodec: {1}\n"
			"{5}libavformat: {2}\n"
			"{5}libswresample: {3}\n"
			"{5}libswscale: {4}",
			ffversion(LIBAVUTIL_VERSION_INT),
			ffversion(LIBAVCODEC_VERSION_INT),
			ffversion(LIBAVFORMAT_VERSION_INT),
			ffversion(LIBSWRESAMPLE_VERSION_INT),
			ffversion(LIBSWSCALE_VERSION_INT),
			SpdLogger::newLineDec
		);
	}
	else {
		SpdLogger::info(LogSystem::FFMPEG,
			"\n{10}libavutil: {0}/{1}\n"
			"{10}libavcodec: {2}/{3}\n"
			"{10}libavformat: {4}/{5}\n"
			"{10}libswresample: {6}/{7}\n"
			"{10}libswscale: {8}/{9}",
			ffversion(LIBAVUTIL_VERSION_INT), ffversion(avutil_version()),
			ffversion(LIBAVCODEC_VERSION_INT), ffversion(avcodec_version()),
			ffversion(LIBAVFORMAT_VERSION_INT), ffversion(avformat_version()),
			ffversion(LIBSWRESAMPLE_VERSION_INT), ffversion(swresample_version()),
			ffversion(LIBSWSCALE_VERSION_INT), ffversion(swscale_version()),
			SpdLogger::newLineDec
		);
	}
#if (LIBAVFORMAT_VERSION_INT) < (AV_VERSION_INT(58,0,0))
	av_register_all();
#endif
}

std::string FFmpeg::Error::msgFmt(const FFmpeg &self, int errorValue, const char *func) {
		char message[AV_ERROR_MAX_STRING_SIZE];
		av_strerror(errorValue, message, AV_ERROR_MAX_STRING_SIZE);
		return fmt::format("Error processing file={}, error={}({}), in function={}.", self.m_filename, errorValue, message, func);
}

FFmpeg::FFmpeg(fs::path const& _filename, int mediaType, std::atomic<bool> const* abort) : m_filename(_filename), m_abort(abort) {
	static std::once_flag static_infos;
	std::call_once(static_infos, &printFFmpegInfo);

	av_log_set_level(AV_LOG_ERROR);
	{
		AVFormatContext *avfctx = avformat_alloc_context();
		if (!avfctx) throw Error(*this, AVERROR(ENOMEM), __PRETTY_FUNCTION__);
		if (abort) {
			avfctx->interrupt_callback.callback = [](void* flag) -> int { return static_cast<std::atomic<bool> const*>(flag)->load(); };
			avfctx->interrupt_callback.opaque = const_cast<std::atomic<bool>*>(abort);
		}
		// Frees the context if it fails
		FFMPEG_CHECKED(avformat_open_input, (&avfctx, m_filename.string().c_str(), nullptr, nullptr), __PRETTY_FUNCTION__);
		m_formatContext.reset(avfctx);
	}
	FFMPEG_CHECKED(avformat_find_stream_info, (m_formatContext.get(), nullptr), __PRETTY_FUNCTION__);
	checkAborted();
	m_formatContext->flags |= AVFMT_FLAG_GENPTS;
	// Find a track and open the codec
#if (LIBAVFORMAT_VERSION_INT) >= (AV_VERSION_INT(59, 0, 100))
	const
#endif
	AVCodec* codec = nullptr;
	m_streamId = av_find_best_stream(m_formatContext.get(), static_cast<AVMediaType>(mediaType), -1, -1, &codec, 0);
	if (m_streamId < 0) throw Error(*this, m_streamId, __PRETTY_FUNCTION__);

	// Possibly the stream defines an audio loudness normalisation factor; read it
	if (!readR128Gain(m_formatContext->streams[m_streamId])) // Prefer EBU R 128 over REPLAYGAIN 
	{
		readReplayGain(m_formatContext->streams[m_streamId]); 
	}

	decltype(m_codecContext) pCodecCtx{avcodec_alloc_context3(codec), avcodec_free_context};
	if (!pCodecCtx) throw Error(*this, AVERROR(ENOMEM), __PRETTY_FUNCTION__);
	FFMPEG_CHECKED(avcodec_parameters_to_context, (pCodecCtx.get(), m_formatContext->streams[m_streamId]->codecpar), __PRETTY_FUNCTION__);
	if (mediaType == AVMEDIA_TYPE_VIDEO) pCodecCtx->thread_count = videoDecoderThreads();  // Must be set before avcodec_open2
	{
		static std::mutex s_avcodec_mutex;
		// ffmpeg documentation is clear on the fact that avcodec_open2 is not thread safe.
		std::lock_guard<std::mutex> l(s_avcodec_mutex);
		FFMPEG_CHECKED(avcodec_open2, (pCodecCtx.get(), codec, nullptr), __PRETTY_FUNCTION__);
	}
	pCodecCtx->workaround_bugs = FF_BUG_AUTODETECT;
	m_codecContext = std::move(pCodecCtx);
}


/**
  * \brief    Fetch the Replay Gain "loudness" factor from the stream
  *
  * \details  Replay Gain is a decibels "loudness" factor that can be used to normalise
  *           the human-perceived loudness of a given audio sample.  It is useful for
  *           normalising the volume of recordings mastered at different volumes.
  *           Libav reads this information in, storing it in the side channel blocks.
  *           This function requests this value from the side channel.
  *
  *           Ref: https://en.wikipedia.org/wiki/ReplayGain
  *                https://www.smithsonianmag.com/smart-news/music-does-get-louder-every-year-835681/
  *
  * \note     The libav function av_stream_get_side_data() has been deprecated
  *           It will need to be updated along with all the others
  *
  * \return   True if any gain tag was read from the file
  */
bool FFmpeg::readReplayGain(const AVStream *stream)
{
	bool gainFound = false;
	m_replayGainDecibels = 0.0;  // 0.0 indicates not defined
	m_replayGainFactor   = 1.0;

	// Only use Replay Gain if the option for normalisation is enabled
	if (stream != nullptr && config["audio/normalize_songs"].b() == true) {
#if (LIBAVFORMAT_VERSION_MAJOR) < 61 // arrived at experimentally with the pipeline
#if (LIBAVFORMAT_VERSION_MAJOR) <= 58
		int replay_gain_size;
#else
		size_t replay_gain_size;
#endif // <=58
		const AVReplayGain *replay_gain = (AVReplayGain *)av_stream_get_side_data(stream, AV_PKT_DATA_REPLAYGAIN, &replay_gain_size);
#else
        // av_packet_side_data_get() appears first in VERSION 58
		size_t replay_gain_size = 0;
        const AVReplayGain *replay_gain = nullptr;
	    const AVCodecParameters *cp = stream->codecpar;
	    const AVPacketSideData *psd = av_packet_side_data_get(cp->coded_side_data, cp->nb_coded_side_data, AV_PKT_DATA_REPLAYGAIN);
        if (psd) {
            replay_gain_size = psd->size;
            replay_gain = static_cast<const AVReplayGain*>(static_cast<const void *>(psd->data)); // double-cast ... is there a better way?
        }
#endif // <60
		if (replay_gain_size > 0 && replay_gain != nullptr) {
			m_replayGainDecibels = static_cast<double>(replay_gain->track_gain);
			m_replayGainDecibels /= 100000.0;   // convert from microbels to decibels
			m_replayGainFactor = calculateLinearGain(m_replayGainDecibels);
			SpdLogger::debug(LogSystem::FFMPEG, "REPLAY Audio Gain is [{0:.2f}] dB, Linear Gain is [{1:.2f}], file={2}", m_replayGainDecibels, m_replayGainFactor, m_filename);
			gainFound = true;
		}
		else {
			SpdLogger::debug(LogSystem::FFMPEG, "No REPLAY Audio Gain in file={}", m_filename);
		}
	}
	return gainFound;
}

/**
  * \brief    Fetch the R128 "loudness" factor from the stream
  *
  * \details  "EBU R128" was adopted as the loudness calculation standard for television & radio.
  *           The recommended LUFS setting for EBU R128 is -23, wheres REPLAYGAIN is -18.
  *           There are arguments about how this is too low, and not everyone uses -23.  
  *           But it is the standard so we will. Ref: https://en.wikipedia.org/wiki/EBU_R_128
  *           This function reads any "r128_track_gain" tag in the file (not album gain)
  *
  * \return   True if any gain tag was read from the file
  */
bool FFmpeg::readR128Gain(const AVStream *stream)
{
	const char *R128_GAIN_TAG = "R128_TRACK_GAIN";
	bool gainFound = false;
	m_replayGainDecibels = 0.0;  // 0.0 indicates not defined
	m_replayGainFactor   = 1.0;

	// Only use Replay Gain if the option for normalisation is enabled
	if (stream != nullptr && config["audio/normalize_songs"].b() == true) {
		const AVDictionaryEntry *r128Tag = av_dict_get(stream->metadata, R128_GAIN_TAG, nullptr, 0);
		if (r128Tag != nullptr) {
			double r128Gain = strtod(r128Tag->value, nullptr);
			if (std::fpclassify(r128Gain) == FP_NORMAL) { // not zero, nan, etc.
				// ref: https://github.com/performous/performous/issues/1078#issuecomment-3206359884  Kudos to @complexlogic
				m_replayGainDecibels = (r128Gain / 256.0) + 5.0;  // +5 to match REPLAYGAIN at -18 LUFS
				m_replayGainFactor = calculateLinearGain(m_replayGainDecibels);
				SpdLogger::debug(LogSystem::FFMPEG, "R128 Audio Gain is [{0:.2f}] dB, Linear Gain is [{1:.2f}], file={2}", m_replayGainDecibels, m_replayGainFactor, m_filename);
				gainFound = true;
			}
		}
		if (!gainFound) {
			SpdLogger::debug(LogSystem::FFMPEG, "No R128 Audio Gain in file={}", m_filename);
		}
	}
	return gainFound;
}


/**
  * \brief    Calculate the linear gain, given a decibels factor
  *
  * \note     This function will return a gain of 1 for zero decibels, but
  *           in this case, it's better to not apply the gain at all
  */
double FFmpeg::calculateLinearGain(double gainInDB) const {
	// Ref: https://stackoverflow.com/a/1149105/1730895
	if (gainInDB == 0.0)
		return 1.0;
	else
		return pow(10.0, gainInDB / 20.0);
}

VideoFFmpeg::VideoFFmpeg(fs::path const& filename, VideoCb videoCb, PositionCb playPosition, std::atomic<bool> const* abort) :
	FFmpeg(filename, AVMEDIA_TYPE_VIDEO, abort), m_playPosition(playPosition), handleVideoData(videoCb) {}

AudioFFmpeg::AudioFFmpeg(fs::path const& filename, int rate, AudioCb audioCb) :
	FFmpeg(filename, AVMEDIA_TYPE_AUDIO), m_rate(rate), handleAudioData(audioCb) {
		// setup resampler
		m_resampleContext.reset(swr_alloc());
		if (!m_resampleContext) throw std::runtime_error("Cannot create resampling context");

#if (LIBAVUTIL_VERSION_INT) >= (AV_VERSION_INT(57,28,100)) // ffmpeg 5.1
	AVChannelLayout inLayout;
	AVChannelLayout outLayout;
	av_channel_layout_default(&outLayout, AUDIO_CHANNELS);
	if (m_codecContext->ch_layout.order != AV_CHANNEL_ORDER_UNSPEC) {
		FFMPEG_CHECKED(av_channel_layout_copy, (&inLayout, &m_codecContext->ch_layout), __PRETTY_FUNCTION__);
	}
	else {
		av_channel_layout_default(&inLayout, m_codecContext->ch_layout.nb_channels);
	}
	av_channel_layout_default(&outLayout, AUDIO_CHANNELS);
	FFMPEG_CHECKED(av_opt_set_chlayout, (m_resampleContext.get(), "in_chlayout", &inLayout, 0), __PRETTY_FUNCTION__);
	FFMPEG_CHECKED(av_opt_set_chlayout, (m_resampleContext.get(), "out_chlayout", &outLayout, 0), __PRETTY_FUNCTION__);
#else
	FFMPEG_CHECKED(av_opt_set_int, (m_resampleContext.get(), "in_channel_layout", m_codecContext->channel_layout ? static_cast<std::int64_t>(m_codecContext->channel_layout) : av_get_default_channel_layout(m_codecContext->channels), 0), __PRETTY_FUNCTION__);
	FFMPEG_CHECKED(av_opt_set_int, (m_resampleContext.get(), "out_channel_layout", av_get_default_channel_layout(AUDIO_CHANNELS), 0), __PRETTY_FUNCTION__);
#endif
	FFMPEG_CHECKED(av_opt_set_int, (m_resampleContext.get(), "in_sample_rate", m_codecContext->sample_rate, 0), __PRETTY_FUNCTION__);
	FFMPEG_CHECKED(av_opt_set_int, (m_resampleContext.get(), "out_sample_rate", static_cast<int>(m_rate), 0), __PRETTY_FUNCTION__);
	FFMPEG_CHECKED(av_opt_set_sample_fmt, (m_resampleContext.get(), "in_sample_fmt", m_codecContext->sample_fmt, 0), __PRETTY_FUNCTION__);
	FFMPEG_CHECKED(av_opt_set_sample_fmt, (m_resampleContext.get(), "out_sample_fmt", AV_SAMPLE_FMT_S16, 0), __PRETTY_FUNCTION__);
	FFMPEG_CHECKED(swr_init, (m_resampleContext.get()), __PRETTY_FUNCTION__);
	}

double FFmpeg::duration() const { return double(m_formatContext->duration) / double(AV_TIME_BASE); }

double FFmpeg::getReplayGainInDecibels() const { return m_replayGainDecibels; }
double FFmpeg::getReplayGainVolumeFactor() const { return m_replayGainFactor; }

void FFmpeg::avformat_close_input(AVFormatContext *fctx) {
	if (fctx) ::avformat_close_input(&fctx);
}
void FFmpeg::avcodec_free_context(AVCodecContext *avctx) {
	if (avctx == nullptr) return;
	::avcodec_free_context(&avctx);
}

void FFmpeg::handleOneFrame() {
	bool read_one = false;
	do {
				std::unique_ptr<AVPacket, std::function<void(AVPacket*)>> pkt(av_packet_alloc(), [] (auto *pkt) { av_packet_free(&pkt); });
		if (!pkt) throw Error(*this, AVERROR(ENOMEM), __PRETTY_FUNCTION__);
		auto ret = av_read_frame(m_formatContext.get(), pkt.get());
		checkAborted();
		if(ret == AVERROR_EOF) {
			// End of file: no more data to read, but the decoder may still hold frames (about one per thread).
			// An empty packet makes it hand them over; it then takes no more packets until seek() flushes it.
			avcodec_send_packet(m_codecContext.get(), nullptr);
			handleSomeFrames();
			throw Eof();
		} else if(ret < 0) {
			throw Error(*this, ret, __PRETTY_FUNCTION__);
		}

		if (pkt->stream_index != m_streamId) continue;

		if (m_skipTo) {
			auto const timestamp = pkt->pts != std::int64_t(AV_NOPTS_VALUE) ? pkt->pts : pkt->dts;
			bool const tooEarly = timestamp != std::int64_t(AV_NOPTS_VALUE) && toSeconds(timestamp) < *m_skipTo;
			if (tooEarly || !(pkt->flags & AV_PKT_FLAG_KEY)) return;  // One packet per call, so that the caller can still stop or seek
			m_skipTo.reset();
			avcodec_flush_buffers(m_codecContext.get());  // Frames before the gap are of no use to those after it
		}

				ret = avcodec_send_packet(m_codecContext.get(), pkt.get());
				if(ret == AVERROR_EOF) {
						// End of file: no more data to read.
						throw Eof();
				} else if(ret == AVERROR(EAGAIN)) {
						// no room for new data, need to get more frames out of the decoder by
						// calling avcodec_receive_frame()
				} else if(ret < 0) {
						throw Error(*this, ret, __PRETTY_FUNCTION__);
				}
		handleSomeFrames();
		read_one = true;
	} while (!read_one);
}

void FFmpeg::seek(double time) {
	// AVSEEK_FLAG_BACKWARD makes sure we always get a keyframe BEFORE the
	// request time, thus it allows us to drop some frames to reach the
	// exact point where asked to seek
	int flags = AVSEEK_FLAG_BACKWARD;
	av_seek_frame(m_formatContext.get(), -1, static_cast<std::int64_t>(time * AV_TIME_BASE), flags);
	// Drop the frames the decoder still holds from the old position, and let it take packets again after an end of file
	avcodec_flush_buffers(m_codecContext.get());
	m_skipTo.reset();
}

void VideoFFmpeg::seek(double time) {
	FFmpeg::seek(time);
	m_dropper.reset();
	m_codecContext->skip_frame = AVDISCARD_DEFAULT;
}

void AudioFFmpeg::seek(double time) {
	FFmpeg::seek(time);
	m_position_in_48k_frames = -1; //kill previous position
}

void FFmpeg::checkAborted() const {
	if (m_abort && *m_abort) throw Error(*this, AVERROR_EXIT, __PRETTY_FUNCTION__);
}

double FFmpeg::toSeconds(std::int64_t timestamp) const {
	auto const* stream = m_formatContext->streams[m_streamId];
	double seconds = double(timestamp) * av_q2d(stream->time_base);
	if (stream->start_time != std::int64_t(AV_NOPTS_VALUE)) seconds -= double(stream->start_time) * av_q2d(stream->time_base);
	return seconds;
}

void FFmpeg::handleSomeFrames() {
		int ret;
		do {
		uFrame frame{av_frame_alloc()};
		if (!frame) throw Error(*this, AVERROR(ENOMEM), __PRETTY_FUNCTION__);
		ret = avcodec_receive_frame(m_codecContext.get(), frame.get());
		if (ret == AVERROR_EOF) {
			// End of file: no more data.
			throw Eof();
		} else if (ret == AVERROR(EAGAIN)) {
			// not enough data to decode a frame, go read more and feed more to the decoder
			break;
		} else if (ret < 0) {
			throw Error(*this, ret, __PRETTY_FUNCTION__);
		}
		// frame is available here
		if (frame->pts != std::int64_t(AV_NOPTS_VALUE)) {
			m_position = toSeconds(frame->pts);
		}
		processFrame(std::move(frame));
	} while (ret >= 0);
}

bool VideoFFmpeg::dropFrame() {
	if (!m_playPosition) return false;
	double const playPosition = m_playPosition();
	auto const action = m_dropper.next(m_position, playPosition, Clock::now());
	// While behind, leave out the frames that no other frame needs
	m_codecContext->skip_frame = m_dropper.behind() ? AVDISCARD_NONREF : AVDISCARD_DEFAULT;
	if (action == FrameDropper::Action::JUMP) {
		SpdLogger::info(LogSystem::FFMPEG, "Decoding is too slow for this video, skipping ahead to a keyframe. File={}, position={:.1f}, late={:.1f} s.", m_filename, playPosition, playPosition - m_position);
		m_skipTo = playPosition;
	}
	return action != FrameDropper::Action::SHOW;
}

VideoFFmpeg::uFrame VideoFFmpeg::convert(uFrame frame) {
	auto const format = static_cast<AVPixelFormat>(frame->format);
	AVPixelFormat const targets[] = {AV_PIX_FMT_YUV420P, AV_PIX_FMT_YUV422P, AV_PIX_FMT_YUV444P, AV_PIX_FMT_NONE};
	uFrame converted{av_frame_alloc()};
	if (!converted) throw Error(*this, AVERROR(ENOMEM), __PRETTY_FUNCTION__);
	converted->format = avcodec_find_best_pix_fmt_of_list(targets, format, 0, nullptr);
	converted->width = frame->width;
	converted->height = frame->height;
	// From RGB (also with a palette), swscale always makes BT.601. From YUV, it leaves the colours as they are.
	bool const fromRgb = av_pix_fmt_desc_get(format)->flags & (AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_PAL);
	converted->colorspace = fromRgb ? AVCOL_SPC_SMPTE170M : frame->colorspace;
	FFMPEG_CHECKED(av_frame_get_buffer, (converted.get(), 0), __PRETTY_FUNCTION__);
	// Creates a new context only if the picture format or size has changed
	m_swsContext.reset(sws_getCachedContext(m_swsContext.release(),
				frame->width, frame->height, format,
				converted->width, converted->height, static_cast<AVPixelFormat>(converted->format),
				SWS_POINT, nullptr, nullptr, nullptr));
	if (!m_swsContext) throw std::runtime_error("Unsupported picture format in video " + m_filename.string());
	sws_scale(m_swsContext.get(), frame->data, frame->linesize, 0, frame->height, converted->data, converted->linesize);
	return converted;
}

void VideoFFmpeg::processFrame(uFrame frame) {
	if (dropFrame()) return;
	int const maxSize = static_cast<int>(Bitmap::maxDimension);
	if (frame->width > maxSize || frame->height > maxSize) throw std::runtime_error("Picture too large in video " + m_filename.string());
	if (!isPlanarYuv8(*frame)) frame = convert(std::move(frame));
	auto const* desc = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame->format));
	VideoFrame f;
	f.timestamp = m_position;
	f.standard = yuvStandard(*frame);
	f.fullRange = isFullRange(static_cast<AVPixelFormat>(frame->format));
	for (unsigned i = 0; i < f.planes.size(); ++i) {
		bool const chroma = i > 0;
		f.planes[i] = {
			frame->data[i], frame->linesize[i],
			AV_CEIL_RSHIFT(frame->width, chroma ? desc->log2_chroma_w : 0),
			AV_CEIL_RSHIFT(frame->height, chroma ? desc->log2_chroma_h : 0)
		};
	}
	for (auto const* buf : frame->buf) if (buf) f.bytes += static_cast<std::size_t>(buf->size);
	f.buffer = std::shared_ptr<AVFrame const>(std::move(frame));  // Not copied: the decoder leaves the data alone while it is in use
	handleVideoData(std::move(f));  // Takes ownership and may block until there is space
}

void AudioFFmpeg::processFrame(uFrame frame) {
	// resample to output
	int out_samples = swr_get_out_samples(m_resampleContext.get(), frame->nb_samples);
	check(out_samples, __PRETTY_FUNCTION__);
	if (out_samples > 0) { // av_samples_alloc() rejects 0 samples
		std::uint8_t *data = nullptr;
		FFMPEG_CHECKED(av_samples_alloc, (&data, nullptr, AUDIO_CHANNELS, out_samples,
				AV_SAMPLE_FMT_S16, 0), __PRETTY_FUNCTION__);
		// Frees the buffer on every path, including when handleAudioData() throws
		std::unique_ptr<std::int16_t, void(*)(void*)> output{reinterpret_cast<std::int16_t*>(data), av_free};
		out_samples = swr_convert(m_resampleContext.get(), &data, out_samples,
				(const std::uint8_t**)&frame->data[0], frame->nb_samples);
		check(out_samples, __PRETTY_FUNCTION__);
		// The output is now an interleaved array of 16-bit samples
		if (m_position_in_48k_frames == -1) {
			m_position_in_48k_frames = static_cast<std::int64_t>(m_position * m_rate + 0.5f);
		}
		handleAudioData(output.get(), out_samples * AUDIO_CHANNELS, m_position_in_48k_frames * AUDIO_CHANNELS /* pass in samples */);
		m_position_in_48k_frames += out_samples;
	}
	m_position += frame->nb_samples * av_q2d(m_formatContext->streams[m_streamId]->time_base);
}


#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
