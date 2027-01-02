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
	void populateMenu();
	SvgTxtTheme& getTextObject(std::string const& txt);

	Audio& m_audio;
	std::unique_ptr<ThemeIntro> theme;
	Menu m_menu;
	bool m_first;
	AnimValue m_selAnim;
	AnimValue m_submenuAnim;
	AnimValue m_webserverNoticeTimeout;
#ifdef USE_WEBSERVER
	static constexpr int MESSAGE_PERIOD = 7;  ///< time for showing messages - seconds of on-time, then off-time
	void draw_notice(std::string const& text, std::string const& smallText, std::string const& qrText);
	bool m_drawNotice = false;
	int m_lastAccess = 0;  ///< The webserver access value last seen, to restart the notice when the setting changes
	std::unique_ptr<SvgTxtThemeSimple> m_noticeSmallText;  ///< A notice's last line, smaller
#endif
#ifdef USE_QRCODE
	QrCodeImage m_noticeQr;
#endif
};
