#include "game.hh"

#include "audio.hh"
#include "configuration.hh"
#include "fs.hh"
#include "graphic/glutil.hh"
#include "graphic/color_trans.hh"
#include "log.hh"
#include "screen.hh"
#include "screenpos.hh"
#include "util.hh"

#include <thread>
#include <stdexcept>
#include <cstdlib>

Game::Game(Window& window):
  m_window(window),
  m_messagePopup(0.0, 1.0), m_textMessage(findFile("message_text.svg"), config["graphic/text_lod"].f()),
  m_loadingProgress(0.0f), m_logo(findFile("logo.svg")), m_logoAnim(0.0, 0.5)
{
	SpdLogger::notice(LogSystem::AUDIO, "Starting the audio subsystem (errors printed on console may be ignored).");
	m_textMessage.dimensions.middle().center(-0.035f);
}

void Game::activateScreen(std::string const& name) {
	newScreen = getScreen(name);
}

void Game::updateScreen() {
	if (!newScreen) return;
	Screen* s = newScreen;  // A local copy in case exit() or enter() want to change screens again
	newScreen = nullptr;
	if (currentScreen) currentScreen->exit();
	currentScreen = nullptr;  // Exception safety, do not remove
	s->enter();
	currentScreen = s;
}

Screen* Game::getScreen(std::string const& name) {
	auto it = screens.find(name);
	if (it != screens.end()){
		return it->second.get();
	}
	throw std::invalid_argument("Screen " + name + " does not exist");
}

void Game::prepareScreen() {
	getCurrentScreen()->prepare();
}

void Game::drawScreen() {
	try {
		getCurrentScreen()->draw();
	} catch (std::runtime_error const& e) {
		reportError(e.what());  // drawn below, with the other notifications
	}
	drawLogo();
	drawNotifications();
}

void Game::loading(std::string const& message, float progress) {
	// TODO: Create a better one, this is quite ugly
	flashMessage(message + " " + std::to_string(int(round(progress*100))) + "%", 0.0f, 0.5f, 0.2f);
	m_loadingProgress = progress;
	m_window.blank();
	m_window.render(*this, [this] { drawLoading(); });
	m_window.swap();
}

void Game::drawLoading() {
	drawLogo();
	drawNotifications();
	const int maxi = 20;
	const float x = 0.3f;
	const float spacing = 0.01f;
	const float sq_size = (2.0f*x - (static_cast<float>(maxi-1)*spacing)) / static_cast<float>(maxi);
	for (float f = 0.0f; f <= m_loadingProgress * maxi; ++f) {
		ColorTrans c(m_window, Color(0.2f, 0.7f, 0.7f, (m_loadingProgress + 1.0f)*0.5f));
		UseShader shader(getShader(m_window, "color"));
		float cx = -x + f * (sq_size + spacing);
		float cy = 0.0f;
		float r = sq_size/2.0f;
		glutil::VertexArray va;
		va.vertex(XScreenPos(cx - r), YScreenPos(cy + r));
		va.vertex(XScreenPos(cx + r), YScreenPos(cy + r));
		va.vertex(XScreenPos(cx - r), YScreenPos(cy -r));
		va.vertex(XScreenPos(cx + r), YScreenPos(cy - r));
		va.draw(GL_TRIANGLE_STRIP);
	}
}

void Game::fatalError(std::string const& message) {
	dialog("FATAL ERROR\n\n" + message);
	m_window.blank();
	m_window.render(*this, [this] { drawNotifications(); });
	m_window.swap();
	std::this_thread::sleep_for(4s);
}

void Game::flashMessage(std::string const& message, float fadeIn, float hold, float fadeOut) {
	m_message = message;
	m_timeToFadeIn = fadeIn;
	m_timeToShow = hold;
	m_timeToFadeOut = fadeOut;
	m_messagePopup.setTarget(fadeIn + hold + fadeOut);
	m_messagePopup.setValue(0.0);
}

void Game::reportError(std::string const& error) {
	auto const now = Clock::now();
	for (auto it = m_recentErrors.begin(); it != m_recentErrors.end();) {
		if (now - it->second > 1s) it = m_recentErrors.erase(it);
		else ++it;
	}
	bool const isNew = m_recentErrors.insert_or_assign(error, now).second;
	if (isNew) SpdLogger::error(LogSystem::LOGGER, "Caught error, exception={}", error);
	// Flashing a message restarts its fade-in, so doing that on every frame would keep it invisible
	if (isNew || m_messagePopup.get() == 0.0) flashMessage("ERROR: " + error);
}

void Game::dialog(std::string const& text) {
	m_dialogTimeOut.setValue(10);
	m_dialog = std::make_unique<Dialog>(text);
}

bool Game::closeDialog() {
	bool ret = !!m_dialog;
	m_dialog.reset();
	return ret;
}

void Game::drawLogo() {
	m_logo.dimensions.fixedHeight(0.125f).left(-0.45f).screenTop(-0.1f + 0.11f * static_cast<float>(smoothstep(m_logoAnim.get())));
	m_logo.draw(m_window);
}

void Game::drawNotifications() {
	double time = m_messagePopup.get();
	if (time != 0.0) {
		bool haveToFadeIn = time <= (m_timeToFadeIn); // Is this fade in?
		bool haveToFadeOut = time >= (m_messagePopup.getTarget() - m_timeToFadeOut); // Is this fade out?
		float fadeValue = 1.0f;

		if (haveToFadeIn) { // Fade in
			fadeValue = float(time / m_timeToFadeIn); // Calculate animation value
		} else if (haveToFadeOut) { // Fade out
			fadeValue = float((m_messagePopup.getTarget() - time) / m_timeToFadeOut); // Calculate animation value
			if (time >= m_messagePopup.getTarget()) m_messagePopup.setTarget(0.0, true); // Reset if fade out finished
		}

		ColorTrans c(m_window, Color::alpha(fadeValue));
		m_textMessage.draw(m_window, m_message); // Draw the message
	}
	// Dialog
	if (m_dialog) {
		m_dialog->draw(m_window);
		if(m_dialogTimeOut.get() == 0) closeDialog();
	}
}

void Game::finished() {
	m_finished = true;
}

Game::~Game() {
	if (currentScreen) currentScreen->exit();
}

bool Game::isFinished() {
	return m_finished;
}
