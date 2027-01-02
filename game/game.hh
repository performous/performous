#pragma once

#include <map>
#include <memory>
#include <cstdint>
#ifdef USE_WEBSERVER
#include <mutex>
#endif
#include <string>
#include <utility>

#include "animvalue.hh"
#include "opengl_text.hh"
#include "graphic/window.hh"
#include "dialog.hh"
#include "playlist.hh"
#include "fbo.hh"
#include "audio.hh"
#include "chrono.hh"
#include "screen.hh"
#include "i18n.hh"

class Game {
  public:
	Game(Window& window);
	~Game();
	/// Adds a screen to the manager
	void addScreen(std::unique_ptr<Screen> s) {
		screens.insert(std::make_pair(s->getName(), std::move(s)));
	}
	/// Switches active screen
	void activateScreen(std::string const& name);
	/// Does actual switching of screens (if necessary)
	void updateScreen();
	/// Prepare (slow loading operations) of the current screen for rendering
	void prepareScreen();
	/// Draws the current screen and possible transition effects
	void drawScreen();
	/// Reload OpenGL resources (after fullscreen toggle etc)
	void reloadGL() { if (currentScreen) currentScreen->reloadGL(); }
	/// Returns pointer to current Screen
	Screen* getCurrentScreen() { return currentScreen; }
	/// Returns pointer to Screen for given name
	Screen* getScreen(std::string const& name);
	/// Returns a reference to the window
	Window& window() { return m_window; }

	/// Draw a loading progress indication
	void loading(std::string const& message, float progress);
	/// Internal rendering function for loading indicator
	void drawLoading();
	/// Draw an error notification and quit
	void fatalError(std::string const& message);
	/// Set a message to flash in current screen
	void flashMessage(std::string const& message, float fadeIn=0.5f, float hold=1.5f, float fadeOut=1.0f);
	/// Log an error and show it as a flash message. An error that keeps coming, e.g. on every frame, is logged only once,
	/// and its message comes back each time it has faded out.
	void reportError(std::string const& error);
	void requestScreenshot() { m_screenshotRequested = true; }
	bool consumeScreenshotRequest() {
		bool const requested = m_screenshotRequested;
		m_screenshotRequested = false;
		return requested;
	}
	void recordScreenshot(std::string path) {
		m_lastScreenshot = std::move(path);
		++m_screenshotSequence;
	}
	std::string const& lastScreenshot() const { return m_lastScreenshot; }
	std::uint64_t screenshotSequence() const { return m_screenshotSequence; }
	/// Create a new dialog message
	void dialog(std::string const& text);
	/// Close dialog and return true if it was opened in the first place
	bool closeDialog();
	/// Returns true if dialog is open
	bool isDialogOpen() { return !!m_dialog; }
	/// Draw dialogs & flash messages, called automatically by drawScreen
	void drawNotifications();

	/// Sets finished to true
	void finished();
	/// Returns finished state
	bool isFinished();
	/// Show performous logo
	void showLogo(bool show = true) { m_logoAnim.setTarget(show ? 1.0 : 0.0); }
	/// Draw the logo
	void drawLogo();
	///global playlist access
	PlayList& getCurrentPlayList() { return currentPlaylist; }
#ifdef USE_WEBSERVER
	/// What the webserver last reported
	struct WebserverMessage {
		std::string text;  ///< The address to open (a URL) once it runs, until then what it is doing
		bool reachable = false;  ///< text is an address that other devices on the network can open
	};
	/// Called from the webserver's thread
	void notificationFromWebserver(std::string const& text, bool reachable = false) {
		std::lock_guard<std::mutex> lock(m_webserverMutex);
		m_webserverMessage.text = text;
		m_webserverMessage.reachable = reachable;
	}
	WebserverMessage subscribeWebserverMessages() {
		std::lock_guard<std::mutex> lock(m_webserverMutex);
		return m_webserverMessage;
	}
#endif

	Window& getWindow() { return m_window; }
	Audio& getAudio() { return m_audio; }

private:
	Window& m_window;
	Audio m_audio;

public:
	input::Controllers controllers;

private:
	bool m_finished = false;
	bool m_screenshotRequested = false;
	std::string m_lastScreenshot;
	std::uint64_t m_screenshotSequence = 0;
	typedef std::map<std::string, std::unique_ptr<Screen>> screenmap_t;
	screenmap_t screens;
	Screen* newScreen = nullptr;
	Screen* currentScreen = nullptr;
	PlayList currentPlaylist;
	// Flash messages members
	float m_timeToFadeIn;
	float m_timeToFadeOut;
	float m_timeToShow;
	std::string m_message;
	AnimValue m_messagePopup;
	SvgTxtTheme m_textMessage;
	std::map<std::string, Time> m_recentErrors;  ///< When each error of the last second was last reported
	float m_loadingProgress;
	Texture m_logo;
	AnimValue m_logoAnim;
	AnimValue m_dialogTimeOut;
	// Dialog members
	std::unique_ptr<Dialog> m_dialog;
#ifdef USE_WEBSERVER
	std::mutex m_webserverMutex;  ///< Protects m_webserverMessage
	WebserverMessage m_webserverMessage{"Trying to connect to webserver", false};
#endif
};
