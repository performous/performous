#pragma once

#include "chrono.hh"

#include <optional>

/// Decides what to do with each decoded frame of a video that may have fallen behind the music, so that it can catch up.
/// It contains no ffmpeg or OpenGL. Positions are in seconds of the video.
class FrameDropper {
public:
	enum class Action {
		SHOW,  ///< In time, or late but still visible
		DROP,  ///< Too late to be seen: do not spend any more time on it
		JUMP   ///< Drop it, and skip ahead to a keyframe not yet due: decoding is too slow to catch up
	};
	static constexpr double hiddenAfter = 0.4;  ///< A video this late (seconds) is not shown
	static constexpr double behindAfter = 0.1;  ///< A video this late (seconds) should be decoded faster
	static constexpr Seconds patience = 2s;  ///< How long a hidden video gets to show that it is catching up
	static constexpr double minCatchUp = 0.2;  ///< How much less late (seconds) it must be by then

	/// Judge a frame by its position and the position being played now
	Action next(double framePosition, double playPosition, Time now) {
		double const late = playPosition - framePosition;
		if (late <= 0.0) m_behind = false;
		else if (late > behindAfter) m_behind = true;
		if (late < hiddenAfter) {
			m_hiddenSince.reset();
			return Action::SHOW;
		}
		if (!m_hiddenSince) {
			m_hiddenSince = now;
			m_hiddenLate = late;
		} else if (now - *m_hiddenSince >= patience) {
			bool const catchingUp = late <= m_hiddenLate - minCatchUp;
			m_hiddenSince = now;
			m_hiddenLate = late;
			if (!catchingUp) return Action::JUMP;
		}
		return Action::DROP;
	}
	/// Is the video late enough that the decoder should leave out what it can?
	bool behind() const { return m_behind; }
	/// Forget the past, after a seek
	void reset() { *this = FrameDropper(); }

private:
	bool m_behind = false;
	std::optional<Time> m_hiddenSince;  ///< Since when the video has been hidden (or was last judged while hidden)
	double m_hiddenLate = 0.0;  ///< How late it was then
};
