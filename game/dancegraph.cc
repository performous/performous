#include "dancegraph.hh"
#include "configuration.hh"
#include "song.hh"
#include "i18n.hh"
#include "graphic/view_trans.hh"

#include <fmt/format.h>

#include <stdexcept>
#include <algorithm>

namespace {
	// Position mappings for panels
	static const float mapping4[max_panels] = {0, 1, 2, 3,-1,-1,-1,-1,-1,-1};
	static const float mapping5[max_panels] = {0, 1, 3, 4, 2,-1,-1,-1,-1,-1};
	static const float mapping6[max_panels] = {0, 2, 3, 5, 1, 4,-1,-1,-1,-1};
	static const float mapping7[max_panels] = {0, 2, 4, 6, 1, 5, 3,-1,-1,-1};
	static const float mapping8[max_panels] = {0, 3, 4, 7, 1, 6, 2, 5,-1,-1};
	static const float mapping10[max_panels] = {0, 3, 4, 7, 1, 6, 2, 5,-1,-1};
	#if 0 // Here is some dummy gettext calls to populate the dictionary
	_("Beginner") _("Easy") _("Medium") _("Hard") _("Challenge")
	#endif
	const std::string diffv[] = { "Beginner", "Easy", "Medium", "Hard", "Challenge" };
	const float past = -0.3f; // Relative time from cursor that is considered past (out of screen)
	const float future = 2.0f; // Relative time from cursor that is considered future (out of screen)
	const float timescale = 12.0f; // Multiplier to get graphics units from time
	const float texCoordStep = -0.25f; // Four beat lines per beat texture
	// Note: t is difference from playback time so it must be in range [past, future]
	float time2y(double t) { return timescale * (static_cast<float>(t) - past) / (future - past); }
	float time2a(double t) {
		float a = static_cast<float>(clamp(1.0 - t / future)); // Note: we want 1.0 alpha already at zero t.
		return std::pow(a, 0.8f); // Nicer curve
	}
	const double maxTolerance = DanceEngine::maxTolerance;

	std::string getRank(double error) {
		double ac = DanceEngine::accuracy(error);
		if (error < 0.0) {
			if (ac > .90) return _("Perfect!");
			if (ac > .80) return _("Excellent!-");
			if (ac > .70) return _("Great!-");
			if (ac > .60) return _(" Good!- ");
			if (ac > .40) return _("  OK!-  ");
			if (ac > .20) return _("Late!-");
			return _("Way off!");
		} else {
			if (ac > .90) return _("Perfect!");
			if (ac > .80) return _("-Excellent!");
			if (ac > .70) return _("-Great!");
			if (ac > .60) return _(" -Good! ");
			if (ac > .40) return _("  -OK!  ");
			if (ac > .20) return _("-Early!");
			return _("Way off!");
		}
	}
}


/// Constructor
DanceGraph::DanceGraph(Game &game, Audio& audio, Song const& song, input::DevicePtr dev):
  InstrumentGraph(game, audio, song, dev),
  m_level(DanceDifficulty::BEGINNER),
  m_engine(*this, song.stops),
  m_beat(findFile("dancebeat.svg")),
  m_arrows(findFile("arrows.svg")),
  m_arrows_cursor(findFile("arrows_cursor.svg")),
  m_arrows_hold(findFile("arrows_hold.svg")),
  m_mine(findFile("mine.svg"))
{
	// Initialize some arrays
	for (size_t i = 0; i < max_panels; i++) {
		m_pressed_anim[i] = AnimValue(0.0, 4.0);
		m_arrow_map[i] = -1;
	}

	if(m_song.danceTracks.empty())
		throw std::runtime_error("Could not find any dance tracks.");
	changeTrack(0); // Get an initial game mode and notes for it
	setupJoinMenu(); // Finally setup the menu
}


void DanceGraph::setupJoinMenu() {
	m_menu.clear();
	updateJoinMenu();
	// Populate root menu
	m_menu.add(MenuOption(_("Ready!"), _("Start performing!")));
	{ // Create track selector
		ConfigItem::OptionList ol;
		unsigned short i = 0, cur = 0;
		// Add tracks to option list
		for (auto it = m_song.danceTracks.begin(); it != m_song.danceTracks.end(); ++it, ++i) {
			ol.push_back(it->first);
			if (m_gamingMode == it->first) cur = i; // Find the index of current track
		}
		m_selectedTrack = ConfigItem(ol); // Create a ConfigItem from the option list
		m_selectedTrack.select(cur); // Set the selection to current level
		m_menu.add(MenuOption("", _("Select track"))).changer(m_selectedTrack); // MenuOption that cycles the options
		m_menu.back().setDynamicName(m_trackOpt); // Set the title to be dynamic
	}
	{ // Create difficulty opt
		ConfigItem::OptionList ol;
		unsigned short i = 0, cur = 0;
		// Add difficulties to the option list
		for (auto level = 0; level < to_underlying(DanceDifficulty::COUNT); ++level) {
			if (difficulty(DanceDifficulty(level), true)) {
				ol.push_back(std::to_string(level));
				if (DanceDifficulty(level) == m_level) cur = i;
				++i;
			}
		}
		m_selectedDifficulty = ConfigItem(ol); // Create a ConfigItem from the option list
		m_selectedDifficulty.select(cur); // Set the selection to current level
		m_menu.add(MenuOption("", _("Select difficulty"))).changer(m_selectedDifficulty); // MenuOption that cycles the options
		m_menu.back().setDynamicName(m_difficultyOpt); // Set the title to be dynamic
	}
	m_menu.add(MenuOption(_("Quit"), _("Exit to song browser"))).screen("Songs");
}

void DanceGraph::updateJoinMenu() {
	m_trackOpt = getTrack();
	m_difficultyOpt = getDifficultyString();
}

/// Attempt to select next/previous game mode
void DanceGraph::changeTrack(int direction) {
	// Cycling
	if (direction == 0) {
		m_curTrackIt = m_song.danceTracks.find("dance-single");
		if (m_curTrackIt == m_song.danceTracks.end())
			m_curTrackIt = m_song.danceTracks.begin();
	} else if (direction > 0) {
		++m_curTrackIt;
		if (m_curTrackIt == m_song.danceTracks.end()) m_curTrackIt = m_song.danceTracks.begin();
	} else if (direction < 0) {
		if (m_curTrackIt == m_song.danceTracks.begin()) m_curTrackIt = (--m_song.danceTracks.end());
		else --m_curTrackIt;
	}
	finalizeTrackChange();
}

/// Attempt to select a specific game mode
void DanceGraph::setTrack(const std::string& track) {
	auto it = m_song.danceTracks.find(track);
	if (it == m_song.danceTracks.end()) return;
	m_curTrackIt = it;
	finalizeTrackChange();
}

void DanceGraph::finalizeTrackChange() {
	// Determine how many arrow lines are needed
	m_gamingMode = m_curTrackIt->first;
	std::string gm = m_gamingMode;
	if (gm == "dance-single") { m_pads = 4u; std::copy(mapping4, mapping4+max_panels, m_arrow_map); }
	else if (gm == "dance-double") { m_pads = 8u; std::copy(mapping8, mapping8+max_panels, m_arrow_map); }
	else if (gm == "dance-couple") { m_pads = 8u; std::copy(mapping8, mapping8+max_panels, m_arrow_map); }
	else if (gm == "dance-solo") { m_pads = 6u; std::copy(mapping6, mapping6+max_panels, m_arrow_map); }
	else if (gm == "pump-single") { m_pads = 5u; std::copy(mapping5, mapping5+max_panels, m_arrow_map); }
	else if (gm == "pump-double") { m_pads = 10u; std::copy(mapping10, mapping10+max_panels, m_arrow_map); }
	else if (gm == "pump-couple") { m_pads = 10u; std::copy(mapping10, mapping10+max_panels, m_arrow_map); }
	else if (gm == "ez2-single") { m_pads = 5u; std::copy(mapping5, mapping5+max_panels, m_arrow_map); }
	else if (gm == "ez2-double") { m_pads = 10u; std::copy(mapping10, mapping10+max_panels, m_arrow_map); }
	else if (gm == "ez2-real") { m_pads = 7u; std::copy(mapping7, mapping7+max_panels, m_arrow_map); }
	else if (gm == "para-single") { m_pads = 5u; std::copy(mapping5, mapping5+max_panels, m_arrow_map); }
	else throw std::runtime_error("Unknown track " + gm);

	changeDifficulty(0); // Construct new notes
	setupJoinMenu();
	m_menu.select(1); // Restore selection to the track item
}

/// Get the track string
std::string DanceGraph::getTrack() const {
	return _(m_gamingMode.c_str());
}

/// Get the difficulty as displayable string
std::string DanceGraph::getDifficultyString() const {
	return _(diffv[to_underlying(m_level)].c_str());
}

/// Get a string id for track and difficulty
std::string DanceGraph::getModeId() const {
	return m_gamingMode + " - " + diffv[to_underlying(m_level)] + (isKeyboard() ? " (kbd)" : "");
}

/// Attempt to change the difficulty by a step
void DanceGraph::changeDifficulty(int delta) {
	int newLevel = to_underlying(m_level) + delta;
	if(newLevel >= to_underlying(DanceDifficulty::COUNT) || newLevel < 0) return; // Out of bounds
	auto it = m_song.danceTracks.find(m_gamingMode);
	if(it->second.find((DanceDifficulty)newLevel) != it->second.end())
		difficulty((DanceDifficulty)newLevel);
	else
		changeDifficulty(delta + (delta < 0 ? -1 : 1));
}

/// Select a difficulty and construct DanceNotes and score normalizer for it
bool DanceGraph::difficulty(DanceDifficulty level, bool check_only) {
	// TODO: error handling
	DanceDifficultyMap const& ddm = m_song.danceTracks.find(m_gamingMode)->second;
	if (ddm.find(level) == ddm.end()) return false;	else if (check_only) return true;
	m_engine.setNotes(ddm.find(level)->second.notes);
	m_level = level;
	m_recorder.chart(m_gamingMode, static_cast<unsigned>(to_underlying(level)));
	updateJoinMenu();
	return true;
}

/// Handles input and some logic
void DanceGraph::engine() {
	double time = m_audio.getPosition();
	time -= config["audio/controller_delay"].f();
	doUpdates();
	m_recorder.frame(time);
	m_engine.settings.missPenalty = config["game/instrument_miss_penalty"].b();
	time = m_engine.beginFrame(time);
	bool difficulty_changed = false;
	// Handle all events
	for (input::Event ev; m_dev->getEvent(ev); ) {
		m_dead = 0; // Keep alive
		// Menu keys
		if (menuOpen() && ev.value != 0.0) {
			if (ev.nav == input::NavButton::START || ev.nav == input::NavButton::CANCEL) m_menu.close();
			else if (ev.nav == input::NavButton::RIGHT) m_menu.action(m_game, 1);
			else if (ev.nav == input::NavButton::LEFT) m_menu.action(m_game, -1);
			else if (ev.nav == input::NavButton::UP) m_menu.move(-1);
			else if (ev.nav == input::NavButton::DOWN) m_menu.move(1);
			difficulty_changed = true;
			// See if anything changed
			if (m_selectedTrack.so() != m_gamingMode) setTrack(m_selectedTrack.so());
			else if (std::stoi(m_selectedDifficulty.so()) != to_underlying(m_level))
				difficulty(DanceDifficulty(std::stoi(m_selectedDifficulty.so())));
			else if (m_rejoin.b()) { unjoin(); m_engine.resetScore(); m_recorder.rejoin(); setupJoinMenu(); m_dev->pushEvent(input::Event()); /* FIXME: HACK? */ }
			// Sync dynamic stuff
			updateJoinMenu();
			continue;  // Menu navigation must not also hit notes or mines
		// Open Menu
		} else if (!menuOpen() && ev.value != 0.0) {
			if (ev.nav == input::NavButton::CANCEL || ev.nav == input::NavButton::START) m_menu.open();
		}
		auto buttonId = to_underlying(ev.button.id);
		if (buttonId < static_cast<decltype(buttonId)>(max_panels)) {
			// Gaming controls
			m_recorder.input(buttonId, ev.value, 0.0);
			m_engine.input(time, static_cast<unsigned>(buttonId), ev.value != 0.0);
			if (ev.value == 0.0) m_pressed_anim[buttonId].setTarget(0.0);
			else m_pressed_anim[buttonId].setValue(1.0);
		}
	}

	// Countdown to start
	double const notesBegin = m_engine.getNotesBeginTime();
	handleCountdown(time, time < notesBegin ? notesBegin : m_jointime+1);

	m_engine.update(time);
	if (difficulty_changed) m_dead = 0; // if difficulty is changed, m_dead would get incorrect
	m_recorder.state(m_engine.score(), m_engine.streak(), m_engine.longestStreak(), 0.0);
}

void DanceGraph::onStop() {
	m_popups.push_back(Popup(_("STOP!"),  Color(1.0f, 0.8f, 0.0f), 2.0f, m_popupText.get()));
}

void DanceGraph::onBigStreak(int streak) {
	m_popups.push_back(Popup(std::to_string(unsigned(streak)) + "\n" + _("Streak!"),
	  Color(1.0f, 0.0f, 0.0f), 1.0f, m_popupText.get()));
}

void DanceGraph::onNotePassed(double time) {
	if (!joining(time)) ++m_dead;  // Increment dead counter (but not while joining)
}

void DanceGraph::saveReport() {
	nlohmann::json charts = nlohmann::json::array();
	for (auto const& c: m_recorder.charts()) {
		auto const& track = m_song.danceTracks.at(c.track).at(DanceDifficulty(c.level));
		charts.push_back({{"track", c.track}, {"difficulty", diffv[c.level]}, {"level", c.level}, {"notes", danceChartToJson(track)}});
	}
	nlohmann::json report = reportBase(m_song.filename);
	report["song"]["stops"] = stopsToJson(m_song.stops);
	report["players"] = {{
		{"instrument", "dance"},
		{"device", reportDevice()},
		{"settings", {
			{"audio/controller_delay", config["audio/controller_delay"].f()},
			{"game/instrument_miss_penalty", config["game/instrument_miss_penalty"].b()},
		}},
		{"charts", charts},
		{"events", m_recorder.entries()},
	}};
	writeReport(report);
}

namespace {
	const float arrowSize = 0.4f; // Half width of an arrow
	const float one_arrow_tex_w = 1.0f / 8.0f; // Width of a single arrow in texture coordinates

	/// Create a symmetric vertex pair for arrow drawing
	void vertexPair(glutil::VertexArray& va, float arrow_i, float y, float ty) {
		if (arrow_i < 0.0f) {
			// Single thing in a texture (e.g. mine)
			va.texCoord(0.0f, ty).vertex(-arrowSize, y);
			va.texCoord(1.0f, ty).vertex(arrowSize, y);
		} else {
			// Arrow from a texture atlas
			va.texCoord(arrow_i * one_arrow_tex_w, ty).vertex(-arrowSize, y);
			va.texCoord((arrow_i+1.0f) * one_arrow_tex_w, ty).vertex(arrowSize, y);
		}
	}
}

/// Draw a dance pad icon using the given texture
void DanceGraph::drawArrow(float arrow_i, Texture& tex, float ty1, float ty2) {
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(tex.type(), tex.id());
	glutil::VertexArray va;
	vertexPair(va, arrow_i, -arrowSize, ty1);
	vertexPair(va, arrow_i,  arrowSize, ty2);
	va.draw();
}

/// Draws the dance graph
void DanceGraph::draw(double time) {
	for (auto const& stop: m_song.stops) {
		if (stop.first >= time) break;
		if (time < stop.first + stop.second) { time = stop.first; break; } // Inside stop
		time -= stop.second;
	}

	auto& window = m_game.getWindow();
	constexpr float kGutterFraction = 0.28f;
	constexpr float kGutterPaddingFraction = 0.03f;
	const float slotWidth = static_cast<float>(m_width.get());
	const float multiplayerBlend = static_cast<float>(m_multiplayerBlend.get());
	const float scoreColumnWidth = kGutterFraction * slotWidth;
	const float gutterWidth = scoreColumnWidth * multiplayerBlend;
	const float trackWidth = slotWidth - gutterWidth;
	const float trackCenterX = 0.5f * gutterWidth;
	const float trackLeftX = trackCenterX - 0.5f * trackWidth;
	const TrackLayout layout{
		XScreenPos(slotWidth),
		XScreenPos(trackWidth),
		XScreenPos(trackCenterX),
		XScreenPos(trackLeftX - 0.5f * scoreColumnWidth),
		XScreenPos(scoreColumnWidth - 2.0f * kGutterPaddingFraction * slotWidth)
	};
	ViewTrans view(window, XScreenPos(static_cast<float>(m_cx.get())), YScreenPos(0.0f), 0.75f);  // Apply a per-player local perspective
	{
		using namespace glmath;
		// Some matrix magic to get the viewport right
		float temp_s = (layout.trackWidth / 8.0f).rawValue(); // Allow for 8 pads to fit on a track
		Transform trans(window, translate(vec3(layout.trackCenterX, YScreenPos(-0.5f), 0.0f)) * scale(temp_s));

		// Draw the "neck" graph (beat lines)
		drawBeats(time);

		// Arrows on cursor
		{
			UseShader us(getShader(window, "dancenote"));
			m_uniforms.clock = static_cast<float>(time);
			m_uniforms.noteType = 0;
			m_uniforms.scale = getScale();
			for (unsigned arrow_i = 0; arrow_i < m_pads; ++arrow_i) {
				float l = static_cast<float>(m_pressed_anim[arrow_i].get());
				m_uniforms.hitAnim = l;
				m_uniforms.position = glmath::vec2(panel2x(static_cast<float>(arrow_i)), time2y(0.0));
				glBufferSubData(GL_UNIFORM_BUFFER, m_uniforms.offset(), m_uniforms.size(), &m_uniforms);
				drawArrow(static_cast<float>(arrow_i), m_arrows_cursor);
			}
		}

		// Draw the notes
		if (time == time) { // Check that time is not NaN
			for (auto& n: m_engine.notes()) {
				if (n.note.end - time < past) continue;
				if (n.note.begin - time > future) continue;
				drawNote(n, time); // Let's just do all the calculating in the sub, instead of passing them as a long list
			}
		}
	}
	drawInfo(time, layout); // Go draw some texts and other interface stuff
}

void DanceGraph::drawBeats(double time) {
	auto& window = m_game.getWindow();
	UseTexture tex(window, m_beat);
	glutil::VertexArray va;
	float texCoord = 0.0f;
	double tBeg = 0.0f, tEnd;
	float w = static_cast<float>(0.5f * static_cast<float>(m_pads) * getScale());
	for (auto it = m_song.beats.begin(); it != m_song.beats.end() && tBeg < future; ++it, texCoord += texCoordStep, tBeg = tEnd) {
		tEnd = *it - time;
		//if (tEnd < past) continue;
		/*if (tEnd > future) {
			// Crop the end off
			texCoord -= texCoordStep * (tEnd - future) / (tEnd - tBeg);
			tEnd = future;
		}*/
		glm::vec4 c(1.0f, 1.0f, 1.0f, static_cast<float>(time2a(tEnd)));
		va.color(c).normal(0.0f, 1.0f, 0.0f).texCoord(0.0f, texCoord).vertex(-w, time2y(tEnd));
		va.color(c).normal(0.0f, 1.0f, 0.0f).texCoord(1.0f, texCoord).vertex(w, time2y(tEnd));
	}
	va.draw();
}

/// Draws a single note (or hold)
void DanceGraph::drawNote(DanceNote& note, double time) {
	auto& window = m_game.getWindow();
	double tBeg = note.note.begin - time;
	double tEnd = note.note.end - time;
	float arrow_i = note.note.note;
	bool mine = note.note.type == Note::Type::MINE;
	float x = panel2x(arrow_i);
	float yBeg = time2y(tBeg);
	float yEnd = time2y(tEnd);

	// Did we hit it?
	if (note.isHit && (note.releaseTime || std::abs(tEnd) < maxTolerance) && note.hitAnim.getTarget() == 0.0) {
		if (mine) note.hitAnim.setRate(1.0);
		note.hitAnim.setTarget(1.0, false);
	}
	double glow = note.hitAnim.get();

	{
		UseShader us(getShader(window, "dancenote"));
		m_uniforms.hitAnim = static_cast<float>(glow);
		m_uniforms.clock = static_cast<float>(time);
		m_uniforms.scale = getScale();

		if (yEnd - yBeg > arrowSize) {
			// Draw holds
			if (note.isHit && !note.releaseTime) { // The note is being held down
				yBeg = std::max(time2y(0.0f), yBeg);
				yEnd = std::max(time2y(0.0f), yEnd);
			}
			if (note.releaseTime) yBeg = time2y(note.releaseTime.value() - time); // Oh noes, it got released!
			m_uniforms.noteType = 2;
			m_uniforms.position = glmath::vec2(x, yBeg);
			glBufferSubData(GL_UNIFORM_BUFFER, m_uniforms.offset(), m_uniforms.size(), &m_uniforms);
			// Draw begin
			drawArrow(arrow_i, m_arrows_hold, 0.0f, 1.0f/3.0f);
			if (yEnd - yBeg > 0.0f) {
				glActiveTexture(GL_TEXTURE0);
				glBindTexture(m_arrows_hold.type(), m_arrows_hold.id());
				glutil::VertexArray va;
				// Middle
				vertexPair(va, arrow_i, arrowSize, 1.0f/3.0f);
				float l = (yEnd - yBeg) / getScale();
				float yMid = std::max(l-arrowSize, arrowSize);
				vertexPair(va, arrow_i, yMid, 2.0f/3.0f);
				// End
				vertexPair(va, arrow_i, l, 1.0f);
				va.draw();
			}
		} else {
			// Draw short note
			if (mine && note.isHit) yBeg = time2y(0.0);
			m_uniforms.noteType = (mine ? 3 : 1);
			m_uniforms.position = glmath::vec2(x, yBeg);
			glBufferSubData(GL_UNIFORM_BUFFER, m_uniforms.offset(), m_uniforms.size(), &m_uniforms);
			drawArrow((mine ? -1 : arrow_i), (mine ? m_mine : m_arrows));
		}
	}

	// Draw a text telling how well we hit
	double alpha = 1.0 - glow;
	if (!mine && note.isHit) {
		std::string text;
		if (!note.releaseTime && tBeg < tEnd) { // Is being held down and is a hold note
			text = "HOLD";
			alpha = glow = 1.0;
		} else if (glow > 0.0) { // Released already, display rank
			text = note.score ? getRank(note.error) : "FAIL!";
		}
		if (!text.empty()) {
			double sc = getScale() * 0.6 * arrowSize * (3.0 + glow);
			Transform trans(window, glmath::translate(glmath::vec3(0.0f, 0.0f, 0.5f * static_cast<float>(glow)))); // Slightly elevated
			ColorTrans c(window, Color::alpha(static_cast<float>(std::sqrt(alpha))));
			m_popupText->render(_(text));
			m_popupText->dimensions().middle(x).center(time2y(0.0f) / Window::virtH()).stretch(static_cast<float>(sc), YScreenPos(static_cast<float>(sc/2.0) / Window::virtH()));
			m_popupText->draw(window);
		}
	}
}

/// Draw popups and other info texts
void DanceGraph::drawInfo(double /*time*/, TrackLayout const& layout) {
	auto& window = m_game.getWindow();
	if (!menuOpen()) {
		// Match GuitarGraph's projected score height ((z0 / (z0 + 0.75)) * 0.26 * w ≈ 0.173 * w)
		const YScreenPos scoreHeight(0.173f * layout.slotWidth.rawValue());
		const YScreenPos streakHeight = scoreHeight * 0.75f;
		// Draw scores
		{
			ColorTrans c(window, Color(0.1f, 0.3f, 1.0f, 0.9f));
			m_scoreText->render(fmt::format("{:04d}", getScore()));
			m_scoreText->dimensions().middle(layout.scoreCenterX).fitInside(layout.scoreMaxWidth, scoreHeight).screenCenter(0.025f);
			m_scoreText->draw(window);
		}
		// Draw streak counter
		{
			ColorTrans c(window, Color(0.6f, 0.6f, 0.7f, 0.95f));
			m_streakText->render(std::to_string(unsigned(m_engine.streak())) + "/"
			  + std::to_string(unsigned(m_engine.longestStreak())));
			m_streakText->dimensions().middle(layout.scoreCenterX).fitInside(layout.scoreMaxWidth, streakHeight)
			  .top(m_scoreText->dimensions().y2() - m_scoreText->dimensions().h() * 0.2f);
			m_streakText->draw(window);
		}
	}
	Transform trans(window, glmath::translate(glmath::vec3(layout.trackCenterX, 0.0f, 0.0f)));
	drawPopups();
}
