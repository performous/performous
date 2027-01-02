#include "instrumentgraph.hh"
#include "i18n.hh"
#include "graphic/glutil.hh"
#include "theme.hh"
#include "graphic/view_trans.hh"
#include "config.hh"
#include "gamerecorder.hh"
#include "log.hh"
#include "platform.hh"

namespace {
	const double join_delay = 3.0; // Time after join menu before playing when joining mid-game
	const unsigned death_delay = 20; // Delay in notes after which the player is hidden
}

//const unsigned InstrumentGraph::max_panels = 10; // Maximum number of arrow lines / guitar frets


InstrumentGraph::InstrumentGraph(Game &game, Audio& audio, Song const& song, input::DevicePtr dev):
  m_game(game),
  m_audio(audio), m_song(song),
  m_stream(),
  m_dev(dev),
  m_cx(0.0, 0.2), m_width(0.5, 0.4),
  m_multiplayerBlend(0.0, 0.8),
  m_menu(),
  m_button(findFile("button.svg")),
  m_arrow_up(findFile("arrow_button_up.svg")),
  m_arrow_down(findFile("arrow_button_down.svg")),
  m_arrow_left(findFile("arrow_button_left.svg")),
  m_arrow_right(findFile("arrow_button_right.svg")),
  m_text(findFile("sing_timetxt.svg"), config["graphic/text_lod"].f()),
  m_selectedTrack(),
  m_selectedDifficulty(0),
  m_rejoin(false),
  m_leftymode(false),
  m_pads(),
  m_correctness(1.0, 5.0),
  m_score(),
  m_scoreFactor(),
  m_starmeter(),
  m_streak(),
  m_longestStreak(),
  m_bigStreak(),
  m_countdown(3), // Display countdown 3 secs before note start
  m_dead(),
  m_ready()
{
	double time = m_audio.getPosition();
	m_jointime = time < 0.0 ? -1.0 : time + join_delay;

	m_popupText = std::make_unique<SvgTxtThemeSimple>(findFile("sing_popup_text.svg"), config["graphic/text_lod"].f());
	m_scoreText = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_streakText = std::make_unique<SvgTxtThemeSimple>(findFile("sing_score_text.svg"), config["graphic/text_lod"].f());
	m_menuTheme = std::make_unique<ThemeInstrumentMenu>();
	for (auto& elem: m_pressed) elem = false;
}

InstrumentGraph::~InstrumentGraph() = default;  // For destruction of unique_ptrs (only forward-declared in header)

bool InstrumentGraph::dead() const { return m_jointime != m_jointime || m_dead >= death_delay; }

void InstrumentGraph::setupPauseMenu() {
	m_menu.clear();
	m_menu.add(MenuOption(_("Resume"), _("Back to performing!")));
	if (canSaveReport()) m_menu.add(MenuOption(_("Save for a bug report"), _("Save this game so that it\ncan be attached to a bug report"))).call([this] { saveReport(); });
	m_menu.add(MenuOption(_("Rejoin"), _("Change selections"))).changer(m_rejoin);
	m_menu.add(MenuOption(_("Restart"), _("Start the song\nfrom the beginning"))).screen("Sing");
	m_menu.add(MenuOption(_("Quit"), _("Exit to song browser"))).screen("Songs");
}


void InstrumentGraph::doUpdates() {
	if (!menuOpen() && !m_ready) {
		m_ready = true;
		setupPauseMenu();
	}
}

void InstrumentGraph::togglePause(int) {
	m_audio.togglePause();
}

void InstrumentGraph::quit(int) {
	m_game.activateScreen("Songs");
}

void InstrumentGraph::toggleMenu(int forcestate) {
	if (forcestate == 1) { m_menu.open(); return; }
	else if (forcestate == 0) { m_menu.close(); return; }
	m_menu.toggle();
}


void InstrumentGraph::drawMenu() {
	auto& window = m_game.getWindow();
	ViewTrans view(window, XScreenPos(m_cx.get()), YScreenPos(0.0f), .75f);  // Apply a per-player local perspective
	if (m_menu.empty()) return;
	Dimensions dimensions; // FIXME: bogus aspect ratio (is this fixable?)
	if (getGraphType() == input::DevType::DANCEPAD) dimensions.screenTop().middle().stretch(static_cast<float>(m_width.get()), 1.0);
	else dimensions.screenBottom().middle().fixedWidth(static_cast<float>(std::min(m_width.get(), 0.5)));
	ThemeInstrumentMenu& th = *m_menuTheme;
	th.back_h.dimensions.fixedHeight(0.12f);
	const YScreenPos txth = 0.1f;
	m_arrow_up.dimensions.fixedHeight(txth * .7f);
	m_arrow_down.dimensions.fixedHeight(txth * .7f);
	m_arrow_left.dimensions.fixedHeight(txth * .7f);
	m_arrow_right.dimensions.fixedHeight(txth * .7f);
	const auto cur = &m_menu.current();
	// We need to multiply offset by inverse scale factor to keep it always constant
	// All these vars are ultimately affected by the scaling matrix
	th.option_selected.dimensions.fixedHeight(txth);
	const XScreenPos button_margin = m_arrow_up.dimensions.w() / 2.0f * (isKeyboard() && getGraphType() != input::DevType::DANCEPAD ? 2.0f : 1.0f);
	const float step = txth.rawValue() * 0.7f;
	const XScreenPos horizontalPadding(step * Window::virtH());
	const XScreenPos arrowWidth = (m_arrow_left.dimensions.w() > 0.0f)
		? m_arrow_left.dimensions.w()
		: XScreenPos(txth.rawValue() * 0.7f * Window::virtH());
	const XScreenPos leftMargin = button_margin + arrowWidth + horizontalPadding;
	const XScreenPos rightMargin = leftMargin;
	const YScreenPos h = static_cast<float>(m_menu.getOptions().size()) * step + step;
	YScreenPos y = -h * .5f + step;
	XScreenPos w = m_menu.dimensions.w();
	if (!(w > 0.0f)) {
		for (auto const& option: m_menu.getOptions()) {
			SvgTxtTheme& text = (cur == &option) ? th.option_selected : th.getCachedOption(option.getName());
			text.dimensions.fixedHeight(txth);
			ScreenSize const measured = text.measure(option.getName(), false);
			w = std::max(w, measured.width + leftMargin + rightMargin);
		}
		if (w > 0.0f) {
			m_menu.dimensions.stretch(w, h);
		}
	}
	const float scaleFactor = (w > 0.0f) ? static_cast<float>(std::min(m_width.get(), 0.5) / w.rawValue()) : 1.0f;
	Transform trans(window, glmath::scale(scaleFactor));  // Fit better menu on screen
	XScreenPos leftButtonAnchor = m_menu.dimensions.x1() + button_margin;
	XScreenPos rightButtonAnchor = m_menu.dimensions.x2() - button_margin;
	// Background
	th.bg.dimensions.middle().center().stretch(w, h);
	th.bg.draw(window);
	// Loop through menu items
	w = 0.0f;
	unsigned i = 0;
	for (MenuOptions::const_iterator it = m_menu.begin(); it != m_menu.end(); ++it, ++i) {
		std::string menutext = it->getName();
		SvgTxtTheme* txt = &th.option_selected; // Default: font for selected menu item

		if (cur != &*it) { // Unselected menuoption
			txt = &(th.getCachedOption(menutext));

		// Selected item
		} else {
			// Left/right Icons
			if (getGraphType() == input::DevType::DRUMS) {
				// Drum colors are mirrored
				m_arrow_left.dimensions.right(rightButtonAnchor).center(y);
				m_arrow_right.dimensions.left(leftButtonAnchor).center(y);
			} else {
				m_arrow_left.dimensions.left(leftButtonAnchor).center(y);
				m_arrow_right.dimensions.right(rightButtonAnchor).center(y);
			}
			m_arrow_left.draw(window);
			m_arrow_right.draw(window);

			// Up/down icons
			if (getGraphType() != input::DevType::GUITAR) {
				if (i > 0) { // Up
					m_arrow_up.dimensions.left(leftButtonAnchor).center(y - step);
					m_arrow_up.draw(window);
				}
				if (i < m_menu.getOptions().size()-1) { // Down
					m_arrow_down.dimensions.left(leftButtonAnchor).center(y + step);
					m_arrow_down.draw(window);
				}
			}

			// Draw the key letters for keyboard (not for dancepad)
			if (isKeyboard() && getGraphType() != input::DevType::DANCEPAD) {
				XScreenPos leftx = leftButtonAnchor - button_margin*0.25f;
				XScreenPos rightx = rightButtonAnchor + button_margin*0.25f;
				{
					std::string hintletter = (getGraphType() == input::DevType::GUITAR ? (m_leftymode.b() ? "Z" : "1") : "U");
					SvgTxtTheme& hintfont = th.getCachedOption(hintletter);
					hintfont.dimensions.right(leftx).center(y);
					hintfont.draw(window, hintletter);
				}{
					std::string hintletter = (getGraphType() == input::DevType::GUITAR ? (m_leftymode.b() ? "X" : "2") : "P");
					SvgTxtTheme& hintfont = th.getCachedOption(hintletter);
					hintfont.dimensions.left(rightx).center(y);
					hintfont.draw(window, hintletter);
				}
				// Only drums has up/down
				if (getGraphType() == input::DevType::DRUMS) {
					if (i > 0) {  // Up
						SvgTxtTheme& hintfont = th.getCachedOption("I");
						hintfont.dimensions.left(leftx).center(y - step);
						hintfont.draw(window, "I");
					}
					if (i < m_menu.getOptions().size()-1) {  // Down
						SvgTxtTheme& hintfont = th.getCachedOption("O");
						hintfont.dimensions.left(leftx).center(y + step);
						hintfont.draw(window, "O");
					}
				}
			}
		}
		// Finally we are at the actual menu item text drawing
		ColorTrans c(window, Color::alpha(it->isActive() ? 1.0f : 0.5f));
		txt->dimensions.left(m_menu.dimensions.x1() + leftMargin).center(y).fixedHeight(txth);
		txt->draw(window, menutext);
		w = std::max(w, txt->dimensions.w() + leftMargin + rightMargin); // Calculate the widest entry
		y += step; // Move draw position down for the next option
	}
	// Draw comment text
	if (cur->getComment() != "") {
		//th.comment_bg.dimensions.middle().screenBottom(-0.2);
		//th.comment_bg.draw();
		th.comment.dimensions.middle().screenBottom(-0.12f);
		th.comment.draw(window, cur->getComment());
	}
	// Save the calculated menu dimensions
	m_menu.dimensions.stretch(w, h);
}

void InstrumentGraph::drawPopups() {
	for (auto it = m_popups.begin(); it != m_popups.end(); ) {
		if (!it->draw(m_game.getWindow())) {
			it = m_popups.erase(it);
			continue;
		}
		++it;
	}
}

void InstrumentGraph::handleCountdown(double time, double beginTime) {
	if (!dead() && time < beginTime && time >= beginTime - m_countdown - 1) {
		m_popups.push_back(Popup(m_countdown > 0 ?
		  std::string("- ") +std::to_string(unsigned(m_countdown))+" -" : "Rock On!",
		  Color(0.0f, 0.0f, 1.0f), 2.0f, m_popupText.get()));
		  --m_countdown;
	}
}

Color const& InstrumentGraph::color(unsigned fret) const {
	static Color fretColors[5] = {
		Color(0.0f, 0.9f, 0.0f),
		Color(0.9f, 0.0f, 0.0f),
		Color(0.9f, 0.9f, 0.0f),
		Color(0.0f, 0.0f, 1.0f),
		Color(0.9f, 0.4f, 0.0f)
	};
	if (fret >= m_pads) throw std::logic_error("Invalid fret number in InstrumentGraph::color");
	if (getGraphType() == input::DevType::DRUMS) {
		if (fret == 0) fret = 4;
		else if (fret == 4) fret = 0;
	}
	return fretColors[static_cast<size_t>(fret)];
}

void InstrumentGraph::unjoin() {
	m_jointime = getNaN();
	m_rejoin.b() = false;
	m_score = 0;
	m_starmeter = 0;
	m_streak = 0;
	m_longestStreak = 0;
	m_bigStreak = 0;
	m_countdown = 3;
	m_ready = false;
}

nlohmann::json InstrumentGraph::reportBase(fs::path const& notesFile) const {
	auto os = []() -> std::string {
		switch (Platform::currentOS()) {
			case Platform::HostOS::OS_WIN: return "windows";
			case Platform::HostOS::OS_LINUX: return "linux";
			case Platform::HostOS::OS_MAC: return "macos";
			case Platform::HostOS::OS_BSD: return "bsd";
			default: return "unix";
		}
	};
	return {
		{"format", "performous-game-report"},
		{"formatVersion", 1},
		{"performous", VERSION},
		{"environment", {{"os", os()}}},
		{"song", {{"fingerprint", songFingerprint(notesFile)}, {"format", notesFile.extension().string()}}},
	};
}

std::string InstrumentGraph::reportDevice() const {
	switch (m_dev->source.type) {
		case input::SourceType::KEYBOARD: return "keyboard";
		case input::SourceType::JOYSTICK: return "joystick";
		case input::SourceType::MIDI: return "midi";
		default: return "other";
	}
}

void InstrumentGraph::writeReport(nlohmann::json const& report) {
	try {
		fs::path file = saveGameReport(report);
		m_game.flashMessage(_("Saved for a bug report:") + std::string("\n") + file.filename().string());
	} catch (std::exception const& e) {
		SpdLogger::error(LogSystem::INSTRUMENTS, "Cannot save the game report: {}", e.what());
		m_game.flashMessage(_("Could not save the game for a bug report"));
	}
}
