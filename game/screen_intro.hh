#pragma once

#include "animvalue.hh"
#include "menu.hh"
#include "screen.hh"
#include "theme.hh"
#ifdef USE_QRCODE
#include "qrcode.hh"
#endif

class Audio;
class ThemeIntro;
class SvgTxtTheme;
class MenuOption;

/// intro screen
class ScreenIntro : public Screen {
  public:
	/// constructor
	ScreenIntro(Game &game, std::string const& name, Audio& audio);
	void enter();
	void exit();
	void reloadGL();
	void manageEvent(SDL_Event event);
	void manageEvent(input::NavEvent const& event);
	void draw();

  private:
	void draw_menu_options();
	void draw_webserverNotice();
	void draw_notice(std::string const& text, std::string const& smallText, std::string const& qrText);
	void populateMenu();
	SvgTxtTheme& getTextObject(std::string const& txt);

	Audio& m_audio;
	std::unique_ptr<ThemeIntro> theme;
	Menu m_menu;
	bool m_first;
	AnimValue m_selAnim;
	AnimValue m_submenuAnim;
	AnimValue m_webserverNoticeTimeout;
	int webserversetting = 0;
	// The notices (the webserver's, Net Mike's) are drawn whichever of them is built
	static constexpr int MESSAGE_PERIOD = 7;  ///< time for showing messages - seconds of on-time, then off-time
	bool m_drawNotice = false;
	std::unique_ptr<SvgTxtThemeSimple> m_noticeSmallText;  ///< A notice's last line, smaller
#ifdef USE_QRCODE
	QrCodeImage m_noticeQr;
#endif
};
