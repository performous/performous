#include "attachedpicture.hh"

#include "util.hh"

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <string>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace {
	void closeInput(AVFormatContext* context) { avformat_close_input(&context); }
	using Context = std::unique_ptr<AVFormatContext, decltype(&closeInput)>;

	/// Null if the file can't be opened
	Context open(fs::path const& file) {
		av_log_set_level(AV_LOG_ERROR);
		AVFormatContext* context = nullptr;
		if (avformat_open_input(&context, file.string().c_str(), nullptr, nullptr) < 0) context = nullptr;
		return Context(context, closeInput);
	}

	bool isAttached(AVStream const& stream) { return (stream.disposition & AV_DISPOSITION_ATTACHED_PIC) && stream.attached_pic.size > 0; }

	/// Some containers (e.g. Matroska) can hold the picture as a video stream of a single frame instead of attaching it
	bool isPicture(AVStream const& stream) {
		auto const codec = stream.codecpar->codec_id;
		return codec == AV_CODEC_ID_MJPEG || codec == AV_CODEC_ID_PNG || codec == AV_CODEC_ID_WEBP;
	}

	BinaryBuffer toBuffer(AVPacket const& packet) { return BinaryBuffer(packet.data, packet.data + packet.size); }
}

bool isAudioFile(fs::path const& file) {
	static std::array<std::string, 9> const extensions{ ".mp3", ".m4a", ".aac", ".ogg", ".oga", ".opus", ".flac", ".mka", ".wav" };
	return std::find(extensions.begin(), extensions.end(), toLower(file.extension().string())) != extensions.end();
}

bool hasAttachedPicture(fs::path const& file) {
	auto const context = open(file);
	if (!context) return false;
	for (unsigned i = 0; i < context->nb_streams; ++i) if (isPicture(*context->streams[i])) return true;
	return false;
}

BinaryBuffer readAttachedPicture(fs::path const& file) {
	auto const context = open(file);
	if (!context) throw std::runtime_error("Can't open audio file: " + file.string());
	int pictureStream = -1;
	for (unsigned i = 0; i < context->nb_streams; ++i) {
		AVStream const& stream = *context->streams[i];
		if (isAttached(stream)) return toBuffer(stream.attached_pic);
		if (pictureStream < 0 && isPicture(stream)) pictureStream = static_cast<int>(i);
	}
	if (pictureStream >= 0) {
		auto const freePacket = [](AVPacket* p) { av_packet_free(&p); };
		std::unique_ptr<AVPacket, decltype(freePacket)> const packet(av_packet_alloc(), freePacket);
		while (packet && av_read_frame(context.get(), packet.get()) >= 0) {
			if (packet->stream_index == pictureStream && packet->size > 0) return toBuffer(*packet);
			av_packet_unref(packet.get());
		}
	}
	throw std::runtime_error("No picture in audio file: " + file.string());
}
