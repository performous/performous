#include "screen_intro.hh"

#include "audio.hh"
#include "controllers.hh"
#include "fs.hh"
#include "game.hh"
#include "graphic/color_trans.hh"
#include "graphic/glmath.hh"
#include "i18n.hh"
#include "log.hh"
#include "menu.hh"
#include "platform.hh"
#include "theme.hh"

#include <SDL_timer.h>

#include <algorithm>

ScreenIntro::ScreenIntro(Game &game, std::string const& name, Audio& audio): Screen(game, name), m_audio(audio), m_test(findFile("test.svg")), m_first(true) {
}

void ScreenIntro::enter() {
	getGame().showLogo();

	m_audio.playMusic(getGame(), findFile("menu.ogg"), true);
	m_selAnim = AnimValue(0.0, 10.0);
	m_submenuAnim = AnimValue(0.0, 3.0);
	populateMenu();
	if( m_first ) {
		std::string msg;
		if (!m_audio.hasPlayback()) msg = _("No playback devices could be used.\n");
		if (!msg.empty()) getGame().dialog(msg + _("\nPlease configure some before playing."));
		m_first = false;
	}
	reloadGL();
	webserversetting = config["game/webserver_access"].ui();
	m_audio.playSample("notice.ogg");
	SpdLogger::info(LogSystem::IMAGE, "ScreenIntro::enter(), m_test dimensions: {}", m_test.dimensions);
	Dimensions st(1.0f);
	st.screenTop();
	Dimensions sc(1.0f);
	sc.screenCenter();
	Dimensions sb(1.0f);
	sb.screenBottom();
		
	SpdLogger::info(LogSystem::IMAGE, "ScreenIntro::enter(), st: {}", st);
	SpdLogger::info(LogSystem::IMAGE, "ScreenIntro::enter(), sc: {}", sc);
	SpdLogger::info(LogSystem::IMAGE, "ScreenIntro::enter(), sb: {}", sb);
	
	SpdLogger::info(LogSystem::IMAGE, "ScreenIntro::enter(), Window::virtH: {}", Window::virtH());
}

void ScreenIntro::reloadGL() {
	theme = std::make_unique<ThemeIntro>();
	SpdLogger::info(LogSystem::IMAGE, "ScreenIntro::reloadGL(), theme->bg.dimensions: {}", theme->bg.dimensions);
	theme->bg.dimensions.middle().center().stretch(1.0f, 1.0f);
	SpdLogger::info(LogSystem::IMAGE, "ScreenIntro::reloadGL() after fitInside, theme->bg.dimensions: {}", theme->bg.dimensions);
#ifdef USE_WEBSERVER
	m_noticeSmallText = std::make_unique<SvgTxtThemeSimple>(findFile("intro_webserver_notice.svg"), config["graphic/text_lod"].f());
#endif
#ifdef USE_QRCODE
	m_noticeQr.reset();
#endif
}

void ScreenIntro::exit() {
	m_menu.clear();
	theme.reset();
#ifdef USE_WEBSERVER
	m_noticeSmallText.reset();
#endif
#ifdef USE_QRCODE
	m_noticeQr.reset();
#endif
}

void ScreenIntro::manageEvent(input::NavEvent const& event) {
	input::NavButton nav = event.button;
	if (nav == input::NavButton::CANCEL) {
		if (m_menu.getSubmenuLevel() == 0) m_menu.moveToLast();  // Move cursor to quit in main menu
		else m_menu.closeSubmenu(); // One menu level up
	}
	else if (nav == input::NavButton::DOWN || nav == input::NavButton::MOREDOWN) m_menu.move(1);
	else if (nav == input::NavButton::UP || nav == input::NavButton::MOREUP) m_menu.move(-1);
	else if (nav == input::NavButton::RIGHT && m_menu.getSubmenuLevel() >= 2) m_menu.action(getGame(), 1); // Config menu
	else if (nav == input::NavButton::LEFT && m_menu.getSubmenuLevel() >= 2) m_menu.action(getGame(), -1); // Config menu
	else if (nav == input::NavButton::RIGHT && m_menu.getSubmenuLevel() < 2) m_menu.move(1); // Instrument nav hack
	else if (nav == input::NavButton::LEFT && m_menu.getSubmenuLevel() < 2) m_menu.move(-1); // Instrument nav hack
	else if (nav == input::NavButton::START) m_menu.action(getGame());
	else if (nav == input::NavButton::PAUSE) m_audio.togglePause();
	// Animation targets
	m_selAnim.setTarget(m_menu.curIndex());
	m_submenuAnim.setTarget(m_menu.getSubmenuLevel());
}

void ScreenIntro::manageEvent(SDL_Event event) {
	if (event.type == SDL_KEYDOWN && m_menu.getSubmenuLevel() > 0) {
		// These are only available in config menu
		int key = event.key.keysym.scancode;
		std::uint16_t modifier = event.key.keysym.mod;
		if (key == SDL_SCANCODE_R && modifier & Platform::shortcutModifier() && m_menu.current().value) {
			m_menu.current().value->reset(modifier & KMOD_ALT);
		}
		else if (key == SDL_SCANCODE_S && modifier & Platform::shortcutModifier()) {
			writeConfig(getGame(), modifier & KMOD_ALT);
			getGame().flashMessage((modifier & KMOD_ALT)
				? _("Settings saved as system defaults.") : _("Settings saved."));
		}
	}
}

void ScreenIntro::draw_menu_options() {
	auto& window = getGame().getWindow();
	// Variables used for positioning and other stuff
	XScreenPos wcounter = 0.0f;
	const unsigned showopts = 5; // Show at most 5 options simultaneously
	const XScreenPos x = -0.35f;
	const YScreenPos start_y = -0.15f;
	const float sel_margin = 0.03f;
	const YScreenPos optHeight = 0.04f;
	const float optSpacing = (optHeight + sel_margin).rawValue();
	const MenuOptions &opts = m_menu.getOptions();
	double submenuanim = 1.0 - std::min(1.0, std::abs(m_submenuAnim.get()-m_menu.getSubmenuLevel()));
	theme->back_h.dimensions.fixedHeight(optSpacing);
	theme->back_h.dimensions.stretch(m_menu.dimensions.w(), theme->back_h.dimensions.h());
	// Determine from which item to start
	int start_i = std::min(static_cast<int>(m_menu.curIndex() - 1), static_cast<int>(opts.size() - showopts + (m_menu.getSubmenuLevel() == 2 ? 1 : 0))); // Hack to counter side-effects from displaying the value inside the menu
	if (start_i < 0 || opts.size() == showopts) start_i = 0;

	// Loop the currently visible options
	for (unsigned i = static_cast<unsigned>(start_i), ii = 0; ii < showopts && i < static_cast<unsigned>(opts.size()); ++i, ++ii) {
		MenuOption const& opt = opts[i];
		ColorTrans c(window, Color::alpha(static_cast<float>(submenuanim)));

		// Selection
		if (i == m_menu.curIndex()) {
			// Animate selection higlight moving
			double selanim = m_selAnim.get() - start_i;
			if (selanim < 0.0) selanim = 0.0;
			theme->back_h.dimensions.left(x - sel_margin).center(start_y + static_cast<float>(selanim*(optSpacing)));
			theme->back_h.draw(window);
			// Draw the text, dim if option not available
			{
				ColorTrans textColor(window, Color::alpha(opt.isActive() ? 1.0f : 0.5f));
				theme->option_selected.dimensions.left(x).fixedHeight(optHeight).center(start_y + static_cast<float>(ii*(optSpacing)));
				theme->option_selected.draw(window, _(opt.getName()));
			}
			wcounter = std::max<XScreenPos>(wcounter, theme->option_selected.dimensions.w() + 2.0f * sel_margin); // Calculate the widest entry
			// If this is a config item, show the value below
			if (opt.type == MenuOption::Type::CHANGE_VALUE) {
				++ii; // Use a slot for the value
				theme->option_selected.dimensions.left(x + sel_margin).fixedHeight(optHeight).center(start_y + static_cast<float>((selanim + 1.0) * optSpacing));
				theme->option_selected.draw(window, "<  " + _(opt.value->getValue()) + "  >");
			}

		// Regular option (not selected)
		} else {
			std::string title = _(opt.getName());
			SvgTxtTheme& txt = getTextObject(title);
			ColorTrans textColor(window, Color::alpha(opt.isActive() ? 1.0f : 0.5f));
			txt.dimensions.left(x).fixedHeight(optHeight).center(start_y + static_cast<float>(ii)*(optSpacing));
			txt.draw(window, title);
			wcounter = std::max<XScreenPos>(wcounter, txt.dimensions.w() + 2.0f * sel_margin); // Calculate the widest entry
		}
	}
	m_menu.dimensions.stretch(wcounter, 1.0f);
}

static std::unique_ptr<SvgTxtTheme> testText;

void ScreenIntro::draw() {
	auto& window = getGame().getWindow();
	glutil::GLErrorChecker glerror("ScreenIntro::draw()");
	{
		float anim = static_cast<float>(SDL_GetTicks() % 20000 / 20000.0);
		ColorTrans c(window, glmath::rotate(static_cast<float>(TAU * anim), glmath::vec3(1.0f, 1.0f, 1.0f)));
// 		theme->bg.dimensions.left(-0.5f).top(-0.5f).stretch(1.0f, 1.0f);
		SpdLogger::notice(LogSystem::OPENGL, "bg.dimensions: dim: {}", theme->bg.dimensions);
		theme->bg.draw(window);
	}
	if (m_menu.current().image) {
		m_menu.current().image->dimensions.screenRight(-0.125f).center().fixedHeight(0.6f);
// 		.fitInside(1.0f, 1.0f);
		SpdLogger::notice(LogSystem::IMAGE, "m_menu.current().image.dimensions: {}", m_menu.current().image->dimensions);
		m_menu.current().image->draw(window);
	}
	// Comment
	theme->comment_bg.dimensions.middle().screenBottom(-0.01f);
	SpdLogger::notice(LogSystem::IMAGE, "comment_bg.dimensions: dim: {}", theme->comment_bg.dimensions);
// 	theme->comment_bg.draw(window);
	theme->comment.dimensions.left(-0.48f).center(theme->comment_bg.dimensions.yc());
	SpdLogger::warn(LogSystem::IMAGE, "selected option comment: {}", _(m_menu.current().getComment()));
	theme->comment.draw(window, _(m_menu.current().getComment()));
	// Key help for config
	if (m_menu.getSubmenuLevel() > 0) {
		theme->short_comment_bg.dimensions.stretch(theme->short_comment.dimensions.w() + 0.065f, 0.025f);
		theme->short_comment_bg.dimensions.left(-0.54f).screenBottom(-0.054f);
		theme->short_comment_bg.draw(window);
		theme->short_comment.dimensions.left(-0.48f).center(theme->short_comment_bg.dimensions.yc());
		theme->short_comment.draw(window, _("Ctrl + S to save, Ctrl + R to reset defaults"));
	}
	// Menu
	draw_menu_options();
	draw_webserverNotice();
	if (testText == nullptr) {
		testText = std::make_unique<SvgTxtTheme>(findFile("mainmenu_option_selected.svg"), config["graphic/text_lod"].f());
		testText->dimensions.left(-0.5f).center(0.0f);
		m_test.dimensions.fixedWidth(0.25f).left(-0.4f).screenBottom();
	}
	m_test.draw(window);
	testText->draw(window, "TESTING TEXT DIMENSIONS.");
	testText->measure(testText->getText(), true);
	SpdLogger::notice(LogSystem::OPENGL, "testText: {0}\n\n{2}m_test: {1}", testText->dimensions, m_test.dimensions, SpdLogger::newLineDec);
}

SvgTxtTheme& ScreenIntro::getTextObject(std::string const& txt) {
	if (theme->options.find(txt) != theme->options.end()) return (*theme->options.at(txt).get());
	std::pair<std::string, std::unique_ptr<SvgTxtTheme>> kv = std::make_pair(txt, std::make_unique<SvgTxtTheme>(findFile("mainmenu_option.svg"), config["graphic/text_lod"].f()));
	theme->options.insert(std::move(kv));
	return (*theme->options.at(txt).get());
}

void ScreenIntro::populateMenu() {
	MenuImage imgSing(new Texture(findFile("intro_sing.svg")));
	MenuImage imgPractice(new Texture(findFile("intro_practice.svg")));
	MenuImage imgConfig(new Texture(findFile("intro_configure.svg")));
	MenuImage imgQuit(new Texture(findFile("intro_quit.svg")));
	m_menu.clear();
	m_menu.add(MenuOption(translate_noop("Perform"), translate_noop("Start performing!"), imgSing)).screen("Songs");
	m_menu.add(MenuOption(translate_noop("Practice"), translate_noop("Check your skills or test the microphones."), imgPractice)).screen("Practice");
	// Configure menu + submenu options
	MenuOptions configmain;
	for (auto const& submenu: configMenu) {
		if (!submenu.items.empty()) {
			MenuOptions opts;
			// Process items that belong to that submenu
			for (auto const& item: submenu.items) {
#ifdef USE_WEBSERVER
#else
				if (item.find("game/webserver") != std::string::npos) {
					continue;
				}
#endif
				ConfigItem& c = config[item];
				opts.emplace_back(MenuOption(c.getShortDesc(), c.getLongDesc()));
				opts.back().changer(c);
			}
			configmain.emplace_back(MenuOption(submenu.shortDesc, submenu.longDesc, imgConfig));
			configmain.back().submenu(std::move(opts));
		} else {
			configmain.emplace_back(MenuOption(submenu.shortDesc, submenu.longDesc, imgConfig));
			configmain.back().screen(submenu.name);
		}
	}
	m_menu.add(MenuOption(translate_noop("Configure"), translate_noop("Configure audio and game options."), imgConfig)).submenu(std::move(configmain));
	m_menu.add(MenuOption(translate_noop("Quit"), translate_noop("Leave the game."), imgQuit)).screen("");
}

#ifdef USE_WEBSERVER
/// The webserver notice blinks for MESSAGE_PERIOD: on for some seconds, then off for the same
void ScreenIntro::draw_webserverNotice() {
	if(m_webserverNoticeTimeout.get() == 0) {
		m_drawNotice = !m_drawNotice;
		m_webserverNoticeTimeout.setValue(ScreenIntro::MESSAGE_PERIOD);
	}
	if((webserversetting == 1 || webserversetting == 2) && m_drawNotice) {
		auto const message = getGame().subscribeWebserverMessages();
		// A QR code only if the phone that scans it can connect
		draw_notice(_("Webserver active!\nConnect to this computer"), message.text, message.reachable ? message.text : std::string());
	}
}

void ScreenIntro::draw_notice(std::string const& text, std::string const& smallText, std::string const& qrText) {
	auto& window = getGame().getWindow();
	auto& notice = theme->WebserverNotice;
	constexpr YScreenPos line(0.026f);
	const YScreenPos bottomY = theme->comment_bg.empty() ? YScreenPos(0.45f) : theme->comment_bg.dimensions.y1();

	// Default layout (no QR): centered text near right edge, smallText centered underneath
	notice.setAlign(TextAlign::MIDDLE);
	notice.dimensions.fixedHeight(line * 2.0f).screenRight(-0.005f).bottom(bottomY - 0.01f);
	notice.measure(text, true);

	bool const hasSmall = !smallText.empty();
	if (hasSmall) {
		m_noticeSmallText->render(smallText);
		auto& small = m_noticeSmallText->dimensions();
		small.fixedHeight(0.75f * line).bottom(bottomY);
		notice.dimensions.bottom(small.y1()); // Will still have a healthy gap due to font baselines.
		if (small.w() > notice.dimensions.w()) {
			small.fixedWidth(notice.dimensions.w());
		}
		small.middle(notice.dimensions.xc());
	}

#ifdef USE_QRCODE
	// To the right of the text (the themes centre it on dimensions' x1, y1), level with it, but kept on screen
	constexpr float size = 0.08f;
	constexpr float gap = 0.01f;
	const XScreenPos qrX = 0.49f - size / 2.0f;
	const YScreenPos qrBottom = hasSmall ? m_noticeSmallText->dimensions().y2() : notice.dimensions.y2();
	if (m_noticeQr.draw(window, qrText, qrX, qrBottom, size)) {
		notice.setAlign(TextAlign::RIGHT);
		notice.dimensions.right(m_noticeQr.dimensions().x1() - gap);
		if (hasSmall) {
			m_noticeSmallText->dimensions().right(notice.dimensions.x2());
		}
	}
#else
	(void)qrText;
#endif
	notice.draw(window, text);
	if (hasSmall) {
		m_noticeSmallText->draw(window);
	}
}

#else
void ScreenIntro::draw_webserverNotice() {}
#endif
