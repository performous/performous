#include "screen_intro.hh"

#include "fs.hh"
#include "graphic/glmath.hh"
#include "audio.hh"
#include "i18n.hh"
#include "controllers.hh"
#include "platform.hh"
#include "theme.hh"
#include "menu.hh"
#include "game.hh"
#include "graphic/color_trans.hh"
#ifdef USE_NETMIKE
#include "netmikes.hh"
#endif

#include <SDL_timer.h>

#include <algorithm>

ScreenIntro::ScreenIntro(Game &game, std::string const& name, Audio& audio): Screen(game, name), m_audio(audio), m_first(true) {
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
}

void ScreenIntro::reloadGL() {
	theme = std::make_unique<ThemeIntro>();
	m_noticeSmallText = std::make_unique<SvgTxtThemeSimple>(findFile("intro_webserver_notice.svg"), config["graphic/text_lod"].f());
#ifdef USE_QRCODE
	m_noticeQr.reset();
#endif
}

void ScreenIntro::exit() {
	m_menu.clear();
	theme.reset();
	m_noticeSmallText.reset();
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
	float wcounter = 0.0f;
	const unsigned showopts = 5; // Show at most 5 options simultaneously
	const float x = -0.35f;
	const float start_y = -0.1f;
	const float sel_margin = 0.03f;
	const MenuOptions &opts = m_menu.getOptions();
	double submenuanim = 1.0 - std::min(1.0, std::abs(m_submenuAnim.get()-m_menu.getSubmenuLevel()));
	theme->back_h.dimensions.fixedHeight(0.038f);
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
			theme->back_h.dimensions.left(x - sel_margin).center(static_cast<float>(start_y + selanim*0.065));
			theme->back_h.draw(window);
			// Draw the text, dim if option not available
			{
				ColorTrans c(window, Color::alpha(opt.isActive() ? 1.0f : 0.5f));
				theme->option_selected.dimensions.left(x).center(start_y + static_cast<float>(ii)*0.065f);
				theme->option_selected.draw(window, _(opt.getName()));
			}
			wcounter = std::max(wcounter, theme->option_selected.w() + 2.0f * sel_margin); // Calculate the widest entry
			// If this is a config item, show the value below
			if (opt.type == MenuOption::Type::CHANGE_VALUE) {
				++ii; // Use a slot for the value
				theme->option_selected.dimensions.left(x + sel_margin).center(static_cast<float>(-0.1 + (selanim+1.0)*0.065));
				theme->option_selected.draw(window, "<  " + _(opt.value->getValue()) + "  >");
			}

		// Regular option (not selected)
		} else {
			std::string title = _(opt.getName());
			SvgTxtTheme& txt = getTextObject(title);
			ColorTrans c(window, Color::alpha(opt.isActive() ? 1.0f : 0.5f));
			txt.dimensions.left(x).center(start_y + static_cast<float>(ii)*0.065f);
			txt.draw(window, title);
			wcounter = std::max(wcounter, txt.w() + 2.0f * sel_margin); // Calculate the widest entry
		}
	}
	m_menu.dimensions.stretch(wcounter, 1.0f);
}

void ScreenIntro::draw() {
	auto& window = getGame().getWindow();
	glutil::GLErrorChecker glerror("ScreenIntro::draw()");
	{
		float anim = static_cast<float>(SDL_GetTicks() % 20000 / 20000.0);
		ColorTrans c(window, glmath::rotate(static_cast<float>(TAU * anim), glmath::vec3(1.0f, 1.0f, 1.0f)));
		theme->bg.draw(window);
	}
	if (m_menu.current().image) m_menu.current().image->draw(window);
	// Comment
	theme->comment_bg.dimensions.center().screenBottom(-0.01f);
	theme->comment_bg.draw(window);
	theme->comment.dimensions.left(-0.48f).screenBottom(-0.028f);
	theme->comment.draw(window, _(m_menu.current().getComment()));
	// Key help for config
	if (m_menu.getSubmenuLevel() > 0) {
		theme->short_comment_bg.dimensions.stretch(theme->short_comment.w() + 0.065f, 0.025f);
		theme->short_comment_bg.dimensions.left(-0.54f).screenBottom(-0.054f);
		theme->short_comment_bg.draw(window);
		theme->short_comment.dimensions.left(-0.48f).screenBottom(-0.067f);
		theme->short_comment.draw(window, _("Ctrl + S to save, Ctrl + R to reset defaults"));
	}
	// Menu
	draw_menu_options();
#ifdef USE_NETMIKE
	netmike::updateMicrophones(m_audio);  // Its setting only changes here, in the main menu
#endif
	draw_webserverNotice();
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
#ifndef USE_NETMIKE
				if (item == "audio/net_mikes") continue;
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
namespace {
	/// "1.2.3.4:8000" and the like: what the webserver reports once it runs (anything else is an error message).
	bool isHostAndPort(std::string const& text) {
		auto const colon = text.rfind(':');
		return colon != std::string::npos && colon > 0 && colon + 1 < text.size()
		  && text.find_first_not_of("0123456789abcdefABCDEF.:[]") == std::string::npos;
	}
}
#endif

/// The webserver notice blinks for MESSAGE_PERIOD: on for some seconds, then off for the same. While Net Mike runs,
/// its notice fills the off phases; on its own it stays up, so that phones have time to scan its code.
void ScreenIntro::draw_webserverNotice() {
	if(m_webserverNoticeTimeout.get() == 0) {
		m_drawNotice = !m_drawNotice;
		m_webserverNoticeTimeout.setValue(ScreenIntro::MESSAGE_PERIOD);
	}
	std::string webserverText, webserverAddress, webserverQr;
#ifdef USE_WEBSERVER
	if (webserversetting == 1 || webserversetting == 2) {
		std::string message = getGame().subscribeWebserverMessages();
		webserverText = _("Webserver active!\nConnect to this computer");
		// Until it runs, the webserver reports what it is doing instead
		webserverAddress = isHostAndPort(message) ? "http://" + message : message;
		if (isHostAndPort(message)) webserverQr = webserverAddress;
	}
#endif
	std::string netMikeText, netMikeCode, netMikeQr;
#ifdef USE_NETMIKE
	if (auto const notice = netmike::menuNotice()) {
		netMikeText = _("Net Microphones Active");
		netMikeCode = notice->pairingCode;
		netMikeQr = notice->pairingUri;
	}
#endif
	if (!webserverText.empty() && m_drawNotice) draw_notice(webserverText, webserverAddress, webserverQr);
	else if (!netMikeText.empty()) draw_notice(netMikeText, netMikeCode, netMikeQr);
}

void ScreenIntro::draw_notice(std::string const& text, std::string const& smallText, std::string const& qrText) {
	auto& window = getGame().getWindow();
	auto& notice = theme->WebserverNotice;
	if (smallText.empty()) notice.draw(window, text);
	else {
		// A blank last line keeps the notice where the theme puts it; smallText goes there, in a smaller font and
		// no wider than the text, so that it stays clear of the QR code
		notice.draw(window, text + "\n ");
		float const line = notice.h() / static_cast<float>(std::count(text.begin(), text.end(), '\n') + 2);
		m_noticeSmallText->render(smallText);
		auto& small = m_noticeSmallText->dimensions();
		small.fixedHeight(0.7f * line);
		if (small.w() > notice.w()) small.fixedWidth(notice.w());
		small.middle(notice.dimensions.x1()).center(notice.dimensions.y1() + 0.5f * (notice.h() - line));
		m_noticeSmallText->draw(window);
	}
#ifdef USE_QRCODE
	// To the right of the text (the themes centre it on dimensions' x1, y1), level with it, but kept on screen
	constexpr float size = 0.12f;
	constexpr float gap = 0.015f;
	float const x = std::min(notice.dimensions.x1() + 0.5f * notice.w() + gap + 0.5f * size, 0.49f - 0.5f * size);
	m_noticeQr.draw(window, qrText, x, notice.dimensions.y1() + 0.5f * size, size);
#else
	(void)qrText;
#endif
}
