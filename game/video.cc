#include "video.hh"

#include "ffmpeg.hh"
#include "log.hh"
#include "util.hh"
#include "graphic/color_trans.hh"
#include "graphic/glshader.hh"
#include "graphic/glutil.hh"

#include <cmath>

void VideoTexture::load(VideoFrame const& frame) {
	glutil::GLErrorChecker glerror("VideoTexture::load");
	glActiveTexture(GL_TEXTURE0);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	// Making mipmaps takes longer than sending the picture, so only do it if bilinear filtering would skip pixels without them
	bool const mipmaps = static_cast<float>(frame.width()) > 2.0f * screenW();
	for (std::size_t i = 0; i < m_planes.size(); ++i) {
		auto const& plane = frame.planes[i];
		glBindTexture(GL_TEXTURE_2D, m_planes[i].id());
		if (m_allocated[i].width != plane.width || m_allocated[i].height != plane.height) {
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 4);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
			glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, plane.width, plane.height, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
			m_allocated[i].width = plane.width;
			m_allocated[i].height = plane.height;
		}
		glPixelStorei(GL_UNPACK_ROW_LENGTH, plane.stride);
		glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, plane.width, plane.height, GL_RED, GL_UNSIGNED_BYTE, plane.data);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmaps ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR);
		if (mipmaps) glGenerateMipmap(GL_TEXTURE_2D);
	}
	glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);  // Back to the defaults, which other textures rely on
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	m_width = frame.width();
	m_yuvToRgb = yuvToRgb(frame.standard, frame.fullRange);
	dimensions = Dimensions(static_cast<float>(frame.width()) / static_cast<float>(frame.height())).fixedWidth(1.0f);
}

void VideoTexture::draw(Window& window) const {
	if (empty()) return;
	glutil::GLErrorChecker glerror("VideoTexture::draw");
	for (std::size_t i = m_planes.size(); i-- > 0;) {  // Ends with GL_TEXTURE0 active, as other code expects
		glActiveTexture(GL_TEXTURE0 + static_cast<GLenum>(i));
		glBindTexture(GL_TEXTURE_2D, m_planes[i].id());
	}
	UseShader shader(getShader(window, "video"));
	shader()["yuvToRgb"].setMat4(m_yuvToRgb);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	glutil::VertexArray va;
	va.texCoord(0.0f, 0.0f).vertex(dimensions.x1(), dimensions.y1());
	va.texCoord(1.0f, 0.0f).vertex(dimensions.x2(), dimensions.y1());
	va.texCoord(0.0f, 1.0f).vertex(dimensions.x1(), dimensions.y2());
	va.texCoord(1.0f, 1.0f).vertex(dimensions.x2(), dimensions.y2());
	va.draw();
}

bool Video::tryPop(VideoFrame& f, double timestamp) {
	std::unique_lock<std::mutex> l(m_mutex);

	// if timestamp is out of the queue's range, ask a seek
	// FIXME 4 should be linked to queue depth: we know the frame rate, thus how
	// many frames needed for an arbitrary duration
	m_seek_asked |= timestamp > m_readPosition + 4 || timestamp < m_readPosition;

	m_readPosition = timestamp;

	// if queue is not empty, we are sure will remove at least one element from it.
	// When seeking needed to wake up thread if waiting for rooms.
	if (!m_queue.empty() || m_seek_asked) m_cond.notify_all();

	if (m_seek_asked) return false;

	// discard outdated frames retaining only the most recent frame that is _before_ timestamp
	while (!m_queue.empty() && std::next(m_queue.begin()) != m_queue.end() && std::next(m_queue.begin())->timestamp < timestamp) m_queue.pop_front();

	if (m_queue.empty() || m_queue.front().timestamp > timestamp) return false; // Nothing to deliver

	f = std::move(m_queue.front());
	m_queue.pop_front();
	return true;
}

void Video::push(VideoFrame&& f) {
	std::unique_lock<std::mutex> l(m_mutex);
	auto const hasRoom = [this, bytes = f.bytes] {
		return m_queue.empty() || (m_queue.size() < m_max && (m_queue.size() + 1) * bytes <= m_maxBytes);
	};
	m_cond.wait(l, [&]{ return m_quit || m_seek_asked || hasRoom(); });
	if (m_quit || m_seek_asked) return; // Drop frame when seek/quit asked
	m_queue.emplace_back(std::move(f));
}

Video::~Video() {
	{
		std::lock_guard<std::mutex> l(m_mutex);
		m_quit = true;
	}
	m_cond.notify_all();
	m_grabber.get();
}

Video::Video(fs::path const& _videoFile, double videoGap): m_videoGap(videoGap), m_textureTime(), m_alpha(-0.5f, 1.5f) {
	m_grabber = std::async(std::launch::async, [this, file = _videoFile] {
		try {
			auto const playPosition = [this] { std::lock_guard<std::mutex> l(m_mutex); return m_readPosition; };
			auto ffmpeg = std::make_unique<VideoFFmpeg>(file, [this](auto f) { this->push(std::move(f)); }, playPosition, &m_quit);
			int errors = 0;
			std::unique_lock<std::mutex> l(m_mutex);
			while (!m_quit) {
				if (m_seek_asked) {
					m_seek_asked = false;

					auto seek_pos = m_readPosition;
					// discard all outdated frame. To avoid races between clean and push, clean and push are done in this thread.
					m_queue.clear();

					UnlockGuard<decltype(l)> unlocked(l);  // release lock during seek
					ffmpeg->seek(seek_pos);
					continue;
				}

				try {
					UnlockGuard<decltype(l)> unlocked(l);  // release lock during possibly blocking ffmpeg stuff
					ffmpeg->handleOneFrame();
					errors = 0;
				} catch (FFmpeg::Eof&) {
					{
						UnlockGuard<decltype(l)> unlocked(l);  // release lock for possibly blocking calls
						push(VideoFrame());					   // EOF marker
						SpdLogger::debug(LogSystem::FFMPEG, "File={}, done loading.", file);
					}
					m_cond.wait(l, [this] { return m_quit || m_seek_asked; });
				} catch (std::exception& e) {
					if (m_quit) break;  // Reading was interrupted
					UnlockGuard<decltype(l)> unlocked(l);  // release lock for possibly blocking calls
					SpdLogger::error(LogSystem::FFMPEG, "Error={}, reading file={}.", e.what(), file);
					if (++errors > 2) {
						SpdLogger::error(LogSystem::FFMPEG, "Terminating due to multiple errors, file={}.", file);
						break;
					}
				}
			}
		} catch (std::exception& e) {
			if (m_quit) return;  // Opening was interrupted
			SpdLogger::error(LogSystem::FFMPEG, "Error={}, reading file={}.", e.what(), file);
		}
	});
}

void Video::prepare(double time) {
	if (std::isnan(time)) return;

	// shift video timestamp if gap is declared in song config
	time += m_videoGap;

	VideoFrame videoFrame;
	if (tryPop(videoFrame, time) && !videoFrame.empty()) {
		if (m_texture.empty()) m_alpha.setValue(0.0);  // First frame: start fading in at once
		m_texture.load(videoFrame);
		m_textureTime = videoFrame.timestamp;
	}
}

void Video::render(Window& window, double time) {
	time += m_videoGap;
	double tdist = std::abs(m_textureTime - time);
	m_alpha.setTarget(!m_texture.empty() && tdist < FrameDropper::hiddenAfter ? 1.2f : -0.5f);
	float alpha = static_cast<float>(clamp(m_alpha.get()));
	if (alpha == 0.0f) return;
	ColorTrans c(window, Color::alpha(alpha));
	m_texture.draw(window);
}

void Video::renderBackdrop(Window& window) const {
	float alpha = static_cast<float>(clamp(m_alpha.get()));
	if (alpha == 0.0f) return;
	// Cover a full-width 5:4 area, which fills the background at any wider aspect ratio (Window::resize allows none narrower)
	Dimensions dim(5.0f / 4.0f);
	dim.fixedWidth(1.0f);
	glutil::VertexArray va;
	va.vertex(dim.x1(), dim.y1());
	va.vertex(dim.x2(), dim.y1());
	va.vertex(dim.x1(), dim.y2());
	va.vertex(dim.x2(), dim.y2());
	ColorTrans c(window, Color(0.0f, 0.0f, 0.0f, alpha));
	UseShader shader(getShader(window, "color"));
	va.draw();
}
