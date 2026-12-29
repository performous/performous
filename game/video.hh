#pragma once

#include "animvalue.hh"
#include "texture.hh"
#include "videoframe.hh"
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <future>
#include <mutex>
#include <string>

/// Shows a VideoFrame. The graphics card converts it to RGB, as that takes much less time than sending it an RGB picture.
class VideoTexture {
  public:
	void load(VideoFrame const& frame);
	void draw(Window&) const;
	bool empty() const { return !m_width; }
	Dimensions dimensions;

  private:
	std::array<OpenGLTexture<GL_TEXTURE_2D>, 3> m_planes;  ///< Y, U and V
	std::array<VideoFrame::Plane, 3> m_allocated;  ///< Current size of each texture
	int m_width = 0;
	glmath::mat4 m_yuvToRgb{1.0f};
};

/// class for playing videos
class Video {
  public:
	/// opens given video file
	Video(fs::path const& videoFile, double videoGap = 0.0);
	~Video();
	void prepare(double time);  ///< Load the current video frame into a texture
	void render(Window&, double time);  ///< Render the prepared video frame
	void renderBackdrop(Window&) const;  ///< Black out the background behind the video, fading with it, so it does not show in letterbox gaps
	bool hidesBackground() const { return m_alpha.get() >= 1.0; }  ///< Fully faded in: nothing behind the video, or behind black bars around it, needs drawing
	/// returns Dimensions of video clip
	Dimensions const& dimensions() const { return m_texture.dimensions; }

  private:
	const double m_videoGap;
	VideoTexture m_texture;
	double m_textureTime;
	double m_readPosition = 0.0;
	AnimValue m_alpha;
	std::atomic<bool> m_quit{false};  ///< Set with m_mutex held; also read without it, to stop reading the file
	std::future<void> m_grabber;

	/// trys to pop a video frame from queue
	bool tryPop(VideoFrame& f, double timestamp);
	/// Add frame to queue
	void push(VideoFrame&& f);
	/// Clear and unlock the queue
	void reset();
	/// return timestamp of next frame to read
	double headPosition() const { return m_queue.front().timestamp; }
	/// return timestamp of next frame to read
	double backPosition() const { return m_queue.back().timestamp; }

	std::deque<VideoFrame> m_queue;
	mutable std::mutex m_mutex;
	std::condition_variable m_cond;
	static constexpr std::size_t m_max = 20;  ///< Most frames to keep in the queue...
	static constexpr std::size_t m_maxBytes = 256 * 1024 * 1024;  ///< ...and most memory for them (only 4K and such reach it)
	bool m_seek_asked{false};
};

