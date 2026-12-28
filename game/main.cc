#include "backgrounds.hh"
#include "chrono.hh"
#include "config.hh"
#include "controllers.hh"
#include "database.hh"
#include "engine.hh"
#include "fs.hh"
#include "graphic/glutil.hh"
#include "i18n.hh"
#include "log.hh"
#include "platform.hh"
#include "profiler.hh"
#include "screen.hh"
#include "songs.hh"
#include "graphic/window.hh"
#include "webcam.hh"
#include "webserver.hh"
#include "remote/RemoteControl.hh"
#include "remote/RemoteControlDispatcher.hh"
#include "remote/RemoteControlServer.hh"

// Screens
#include "screen_intro.hh"
#include "screen_songs.hh"
#include "screen_sing.hh"
#include "screen_practice.hh"
#include "screen_audiodevices.hh"
#include "screen_paths.hh"
#include "screen_players.hh"
#include "screen_playlist.hh"

#include <boost/program_options.hpp>
#include <fmt/format.h>
#include <SDL_keyboard.h>
#include <SDL_scancode.h>
#include <spdlog/spdlog.h>

#include <cstdlib>
#include <cstdint>
#include <csignal>
#include <exception>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

static void checkEvents(Game& gm, Time eventTime) {
	Window& window = gm.window();
	SDL_Event event;
	while (SDL_PollEvent(&event) == 1) {
		// Let the navigation system grab any and all SDL events
		gm.controllers.pushEvent(event, eventTime);
		auto type = event.type;
		if (type == SDL_WINDOWEVENT) window.event(event.window.event, event.window.data1, event.window.data2);
		if (type == SDL_QUIT) gm.finished();
		if (type == SDL_KEYDOWN) {
			SDL_Scancode key  = event.key.keysym.scancode;
			std::uint16_t mod = event.key.keysym.mod;
			bool altEnter = (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_KP_ENTER) && mod & KMOD_ALT;  // Alt+Enter
			bool modF = key == SDL_SCANCODE_F && mod & KMOD_CTRL && mod & KMOD_GUI;  // MacOS Ctrl+Cmd+F
			if (altEnter || modF || key == SDL_SCANCODE_F11) {
				config["graphic/fullscreen"].b() = !config["graphic/fullscreen"].b();
				continue; // Already handled here...
			}
			if (key == SDL_SCANCODE_PRINTSCREEN || (key == SDL_SCANCODE_F12 && (mod & Platform::shortcutModifier()))) {
				gm.requestScreenshot();
				continue; // Already handled here...
			}
			if (key == SDL_SCANCODE_F4 && mod & KMOD_ALT) {
				gm.finished();
				continue; // Already handled here...
			}
		}
		// Screens always receive SDL events that were not already handled here
		gm.getCurrentScreen()->manageEvent(event);
	}
	for (input::NavEvent navEvent; gm.controllers.getNav(navEvent); ) {
		input::NavButton nav = navEvent.button;
		// Volume control
		if (nav == input::NavButton::VOLUME_UP || nav == input::NavButton::VOLUME_DOWN) {
			std::string curS = gm.getCurrentScreen()->getName();
			// Pick proper setting
			std::string which_vol = (curS == "Sing" || curS == "Practice")
			  ? "audio/music_volume" : "audio/preview_volume";
			// Adjust value
			if (nav == input::NavButton::VOLUME_UP) ++config[which_vol]; else --config[which_vol];
			// Show message
			gm.flashMessage(config[which_vol].getShortDesc() + ": " + config[which_vol].getValue());
			continue; // Already handled here...
		}
		// If a dialog is open, any nav event will close it
		if (gm.isDialogOpen()) { gm.closeDialog(); }
		// Let the current screen handle other events
		gm.getCurrentScreen()->manageEvent(navEvent);
	}

	// Need to toggle full screen mode or adjust resolution?
	window.resize();
}

void mainLoop(std::string const& songlist) {
	Window window{};
	SpdLogger::info(LogSystem::LOGGER, "Loading assets...");
	TranslationEngine localization;
	TextureLoader m_loader;
	Backgrounds backgrounds;
	Database database(PathCache::getConfigDir() / "database.xml");
	Songs songs(database, songlist);
	loadFonts();

	window.start();
	Game gm(window);
	WebServer server(gm, songs);
	RemoteControl remoteControl;
	RemoteControlServer remoteServer(remoteControl);

	auto& audio = gm.getAudio();

	// Load audio samples
	gm.loading(_("Loading audio samples..."), 0.5f);
	audio.loadSample("drum bass", findFile("sounds/drum_bass.ogg"));
	audio.loadSample("drum snare", findFile("sounds/drum_snare.ogg"));
	audio.loadSample("drum hi-hat", findFile("sounds/drum_hi-hat.ogg"));
	audio.loadSample("drum tom1", findFile("sounds/drum_tom1.ogg"));
	audio.loadSample("drum cymbal", findFile("sounds/drum_cymbal.ogg"));
	//audio.loadSample("drum tom2", findFile("sounds/drum_tom2.ogg"));
	audio.loadSample("guitar fail1", findFile("sounds/guitar_fail1.ogg"));
	audio.loadSample("guitar fail2", findFile("sounds/guitar_fail2.ogg"));
	audio.loadSample("guitar fail3", findFile("sounds/guitar_fail3.ogg"));
	audio.loadSample("guitar fail4", findFile("sounds/guitar_fail4.ogg"));
	audio.loadSample("guitar fail5", findFile("sounds/guitar_fail5.ogg"));
	audio.loadSample("guitar fail6", findFile("sounds/guitar_fail6.ogg"));
	audio.loadSample("notice.ogg",findFile("notice.ogg"));
	// Load screens
	gm.loading(_("Creating screens..."), 0.7f);
	gm.addScreen(std::make_unique<ScreenIntro>(gm, "Intro", audio));
	gm.addScreen(std::make_unique<ScreenSongs>(gm, "Songs", audio, songs, database));
	gm.addScreen(std::make_unique<ScreenSing>(gm, "Sing", audio, database, backgrounds));
	gm.addScreen(std::make_unique<ScreenPractice>(gm, "Practice", audio));
	gm.addScreen(std::make_unique<ScreenAudioDevices>(gm, "AudioDevices", audio));
	gm.addScreen(std::make_unique<ScreenPaths>(gm, "Paths", audio, songs));
	gm.addScreen(std::make_unique<ScreenPlayers>(gm, "Players", audio, database));
	gm.addScreen(std::make_unique<ScreenPlaylist>(gm, "Playlist", audio, songs, backgrounds));
	gm.activateScreen("Intro");
	gm.loading(_("Entering main menu..."), 0.8f);
	gm.updateScreen();  // exit/enter, any exception is fatal error
	gm.loading(_("Loading complete!"), 1.0f);
	// Main loop
	auto time = Clock::now();
	auto remoteSnapshotTime = time;
	unsigned frames = 0;
	// Each part of a frame is tried on its own: an error in one may come back on every frame, and if it stopped the parts
	// after it too, the game would no longer respond to the player
	auto const tryPart = [&gm](auto const& part) {
		try {
			part();
		} catch (std::runtime_error const& e) {
			gm.reportError(e.what());
		}
	};
	SpdLogger::info(LogSystem::LOGGER, "Assets loaded, entering main loop.");
	while (!gm.isFinished()) {
		Profiler prof("mainloop");
		bool benchmarking = config["graphic/fps"].b();
		if (songs.doneLoading == true && songs.displayedAlert == false) {
			gm.dialog(fmt::format(fmt::runtime(_("Done Loading!\n Loaded {0} songs.")), songs.loadedSongs()));
			songs.displayedAlert = true;
		}
		if (gm.consumeScreenshotRequest()) {
			try {
				gm.recordScreenshot(window.screenshot());
				gm.flashMessage(_("Screenshot taken!"));
			} catch (std::exception& e) {
				SpdLogger::error(LogSystem::IMAGE, "Screenshot failed, exception={}", e.what());
				gm.flashMessage(_("Screenshot failed!"));
			}
		}
		gm.updateScreen();  // exit/enter, any exception is fatal error
		processRemoteCommands(remoteControl, gm, songs);
		if (benchmarking) prof("misc");
		tryPart([&] {
			window.blank();
			// Draw
			window.render(gm, [&gm]{ gm.drawScreen(); });
			if (benchmarking) { glFinish(); prof("draw"); }
		});
		// Display (and wait until next frame)
		window.swap();
		if (benchmarking) { glFinish(); prof("swap"); }
		tryPart([&] {
			updateTextures();
			gm.prepareScreen();
			if (benchmarking) { glFinish(); prof("textures"); }
		});
		if (benchmarking) {
			++frames;
			if (Clock::now() - time > 1s) {
				gm.flashMessage(fmt::format("{} FPS", frames));
				time += 1s;
				frames = 0;
			}
		} else {
			std::this_thread::sleep_until(time + 10ms); // Max 100 FPS
			time = Clock::now();
			frames = 0;
		}
		if (benchmarking) prof("fpsctrl");
		tryPart([&] {
			// Process events for the next frame
			auto eventTime = Clock::now();
			gm.controllers.process(eventTime);
			checkEvents(gm, eventTime);
			if (Clock::now() >= remoteSnapshotTime) {
				updateRemoteSnapshot(remoteControl, gm, songs);
				remoteSnapshotTime += 250ms;
			}
			if (benchmarking) prof("events");
		});
	}

	writeConfig(gm);
}

/// Simple test utility to make mapping of joystick buttons/axes easier
void jstestLoop() {
	try {
		config["graphic/fullscreen"].b() = false;
		config["graphic/window_width"].i() = 640;
		config["graphic/window_height"].i() = 360;
		
		Window window{};
		window.start();
		input::Controllers controllers;
		controllers.enableEvents(true);
		// Main loop
		int oldjoy = -1, oldaxis = -1, oldvalue = -1;
		while (true) {
			SDL_Event e;
			while(SDL_PollEvent(&e) == 1) {
				std::string ret;
				if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_ESCAPE)) {
					return;
				} else if (e.type == SDL_KEYDOWN) {
					SDL_Scancode key = e.key.keysym.scancode;
					ret = fmt::format("Keyboard key={}({}), modifier={}.", int(key), key, SDL_Keymod(e.key.keysym.mod));
				} else if (e.type == SDL_JOYBUTTONDOWN) {
					ret = fmt::format("Joy ID={}, button={}, state={}.", int(e.jbutton.which), int(e.jbutton.button), int(e.jbutton.state));
				} else if (e.type == SDL_JOYAXISMOTION) {
					if ((oldjoy != int(e.jaxis.which)) || (oldaxis != int(e.jaxis.axis)) || (oldvalue != int(e.jaxis.value))) {
						ret = fmt::format("Joy ID={}, axis={}, value={}.", int(e.jaxis.which), int(e.jaxis.axis), int(e.jaxis.value));
						oldjoy = int(e.jaxis.which);
						oldaxis = int(e.jaxis.axis);
						oldvalue = int(e.jaxis.value);
					}
				} else if (e.type == SDL_JOYHATMOTION) {
					ret = fmt::format("Joy ID={}, hat={}, value={}.", int(e.jhat.which), int(e.jhat.hat), int(e.jhat.value));
				}
				if (!ret.empty()) {
					std::cout << ret << std::endl;	
				}
			}
			window.blank(); window.swap();
			std::this_thread::sleep_for(10ms); // Max 100 FPS
		}
	} catch (std::exception& e) {
		SpdLogger::error(LogSystem::CONTROLLERS, "Caught error, exception={}", e.what());
	}
	return;
}

template <typename Container> void confOverride(Container const& c, std::string const& name) {
	if (c.empty()) return;  // Don't override if no options specified
	ConfigItem::StringList& sl = config[name].sl();
	sl.clear();
	std::copy(c.begin(), c.end(), std::back_inserter(sl));
}

void outputOptionalFeatureStatus();

// Fatal error handling: an error popup for users AND a full stack trace for developers.
//
// main() deliberately has no top-level try/catch. Catching an exception in main() means the
// stack has already been unwound by the time we get to handle it: every frame between the
// throw and main() is destroyed, so a debugger or core dump only shows main() and the
// original location of the error is lost; all that survives is the e.what() string.
//
// Instead, this function is installed with std::set_terminate(). When an exception is thrown
// and nothing catches it, the C++ runtime calls std::terminate() *at the throw site, without
// unwinding the stack* (exceptions are two-phase: the runtime first searches for a matching
// catch, and only unwinds once it has found one). So while this function runs, the frames
// of the code that threw are still on the stack, underneath this handler. That lets us:
//   1. get the exception message via std::current_exception() and log it,
//   2. show the user the usual "FATAL ERROR, please report this" popup, and then
//   3. call std::abort(). That raises SIGABRT with the original stack still in place, so
//      gdb stops right there (`bt` shows the throwing function), a core dump has the full
//      backtrace, and on Windows the crash dump / JIT debugger sees the real crash site.
//
// This also covers fatal errors that a try/catch in main() never could: exceptions escaping
// from other threads (songs loader, backgrounds, webcam, webserver...), exceptions thrown
// through noexcept functions, and std::terminate() called directly.
//
// Exceptions that the game can recover from must still be caught where they happen (see the
// per-frame catch in mainLoop()). Note that a try/catch in between, even one that rethrows
// with `throw;`, unwinds the stack up to that point, so this only preserves the stack for
// exceptions that nothing catches.
[[noreturn]] static void fatalErrorHandler() {
	// Guard against recursion (if anything below throws, std::terminate() is called again on
	// this thread) and against several threads failing at once (the others wait here until
	// the first one aborts the process, so only one popup is shown).
	static std::mutex fatalErrorMutex;
	thread_local bool insideHandler = false;
	if (insideHandler) std::abort();
	insideHandler = true;
	std::lock_guard<std::mutex> lock(fatalErrorMutex);

	// Rethrowing and catching here only handles a copy of the exception inside this handler.
	// The stack frames of the original throw are left as they are.
	std::string msg = "std::terminate() was called without an active exception.";
	if (std::exception_ptr eptr = std::current_exception()) {
		try {
			std::rethrow_exception(eptr);
		} catch (std::exception const& e) {
			msg = e.what();
		} catch (...) {
			msg = "Unknown exception (not derived from std::exception).";
		}
	}

	// Log first, and flush, before showing the popup: the popup blocks until the user closes
	// it, and std::abort() skips destructors (including ~SpdLogger, which would normally flush
	// the asynchronous logger), so without this the log could miss the very error it is about.
	if (SpdLogger::initialized()) {
		SpdLogger::error(LogSystem::LOGGER, "Fatal error, exception={}", msg);
		SpdLogger::notice(LogSystem::LOGGER, "More details might be available in {}", toUtf8(PathCache::getLogFilename()));
		// The loggers are asynchronous: flush() only queues a flush request behind the pending
		// messages, and shutdown() waits for that queue to be processed. Both are needed: the
		// file sink is a buffered FILE*, which std::abort() will not flush for us.
		spdlog::default_logger()->flush();
		spdlog::shutdown();
	} else {
		std::cerr << "FATAL ERROR: " << msg << std::endl;
	}

	auto errorMsg = fmt::format(
	"{}"
	"\nIf you think this is a bug in Performous, please report it at \n"
	"  https://github.com/performous/performous/issues"
	, msg);
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "FATAL ERROR", errorMsg.c_str(), nullptr);

	std::abort(); // Not exit(): abort keeps the stack intact for the debugger / core dump.
}

int main(int argc, char** argv) {
	// Installed first so that it covers everything below. See fatalErrorHandler() for why we
	// use this instead of wrapping main() in a try/catch.
	std::set_terminate(fatalErrorHandler);
	std::srand(static_cast<unsigned>(std::time(nullptr)));
	// Parse commandline options
	std::vector<std::string> devices;
	std::vector<std::string> songdirs;
	namespace po = boost::program_options;
	po::options_description opt1("Generic options", 160, 80);
	std::string songlist;
	std::string logLevel;
	opt1.add_options()
	  ("help,h", "Print this message.")
	  ("?,?", "Print this message.")
	  ("log,l", po::value<std::string>(&logLevel)->value_name("<level>"), "Minimum level to log to console. Possible values are: trace, debug, info, notice, warn, error and off. Default is 'notice'. Unless 'trace' is specified, the logfile will always be set to 'debug'.")
	  ("version,v", "Display version number")
	  ("songlist", po::value<std::string>(&songlist)->value_name("<path>"), "Save a list of songs in the specified folder");
	po::options_description opt2("Configuration options", 160, 80);
	opt2.add_options()
	  ("audio", po::value<std::vector<std::string> >(&devices)->value_name("<device>")->composing(), "Specify a string to match audio devices to use; see audiohelp for details.")
	  ("audiohelp", "Print audio related information")
	  ("jstest", "Utility to get joystick button mappings");
	po::options_description opt3("Hidden options");
	opt3.add_options()
	  ("songdir", po::value<std::vector<std::string> >(&songdirs)->composing(), "");
	// Process flagless options as songdirs
	po::positional_options_description p;
	p.add("songdir", -1);
	po::options_description cmdline;
	cmdline.add(opt1).add(opt2);
	po::variables_map vm;
	// Load the arguments
	try {
		po::options_description allopts(cmdline);
		allopts.add(opt3);
		po::store(po::command_line_parser(argc, argv).options(allopts).positional(p).run(), vm);
	}	
	catch (boost::program_options::unknown_option const& e) {
		std::cerr << e.what() << '\n' << std::endl;
		std::cout << cmdline << "\n  Any arguments without a switch are interpreted as song folders.\n" << std::endl;
		return EXIT_SUCCESS;
	}
	catch (std::exception& e) {
		std::cerr << "Error parsing program options. Exception=" << e.what() << std::endl;
		return EXIT_FAILURE;
	}
	po::notify(vm);
	auto levelString = UnicodeUtil::toUpper(logLevel);
	auto levelEnum = spdlog::level::from_str(levelString);
	
	if (levelString != "OFF" && levelEnum == spdlog::level::off) {
		// spdlog::level::off is the default fallback for level::from_str, so only take that value into account if it was explicitly requested.
		levelEnum = spdlog::level::warn; // The default warn is our notice.
	}	
	if (vm.count("version")) {
		std::cout << PACKAGE " " VERSION << std::endl;
		return EXIT_SUCCESS;
	}
	if (vm.count("help") || vm.count("?")) {
		std::cout << cmdline << "\n  Any arguments without a switch are interpreted as song folders.\n" << std::endl;
		return EXIT_SUCCESS;
	}
	PathCache::pathBootstrap();
#if (BOOST_OS_WINDOWS)
	// Before the logger: this sets up the console and Platform::stderr_fd, which the logger's stderr capture
	// redirects. The other way around the capture takes the wrong descriptor and the program never exits.
	Platform platform;
	SpdLogger spdLogger(levelEnum);
#else
	SpdLogger spdLogger(levelEnum);
	Platform platform;  // After the logger: its constructor logs (on macOS)
#endif
	// No try/catch here on purpose: uncaught exceptions go to fatalErrorHandler().
	outputOptionalFeatureStatus();

	readConfig();
	SpdLogger::toggleProfilerLogger();

	if (vm.count("audiohelp")) {
		SpdLogger::notice(LogSystem::LOGGER, "Starting the audio subsystem for audiohelp (errors printed on console may be ignored).");
		Audio audio;
		// Print the devices
		std::cout << portaudio::AudioBackends().dump();
		// Some examples
		std::cout << "Example --audio parameters" << std::endl;
		std::cout << "  --audio \"out=2\"         # Pick first working two-channel playback device" << std::endl;
		std::cout << "  --audio \"dev=1 out=2\"   # Pick device id 1 and assign stereo playback" << std::endl;
		std::cout << "  --audio 'dev=\"HDA Intel\" mics=blue,red'   # HDA Intel with two mics" << std::endl;
		std::cout << "  --audio 'dev=pulse out=2 mics=blue'       # PulseAudio with input and output" << std::endl;
		return EXIT_SUCCESS;
	}
	// Override XML config for options that were specified from commandline or performous.conf
	confOverride(songdirs, "paths/songs");
	confOverride(devices, "audio/devices");
	PathCache::getPaths(); // Initialize paths before other threads start
	if (vm.count("jstest")) { // Joystick test program
		SpdLogger::info(LogSystem::CONTROLLERS, 
			"Starting jstest input test utility.\n"
			"Joystick utility - Touch your joystick to see buttons here\n"
			"Hit ESC (window focused) to quit"
		);
		jstestLoop();
		SpdLogger::info(LogSystem::LOGGER, "Exiting normally.");
		return EXIT_SUCCESS;
	}
	// Run the game init and main loop
	mainLoop(songlist);
	SpdLogger::info(LogSystem::LOGGER, "Exiting normally.");
	return EXIT_SUCCESS; // Do not remove. SDL_Main (which this function is called on some platforms) needs return statement.
}

void outputOptionalFeatureStatus() {
	SpdLogger::notice(LogSystem::LOGGER,
		fmt::runtime(
			"{0} {1} starting...\n"
			"{5}Internationalization:     Enabled.\n"
			"{5}MIDI Hardware I/O:        {2}.\n"
			"{5}Webcam support:           {3}.\n"
			"{5}Webserver support:        {4}.\n"
		),
		PACKAGE,
		VERSION,
		input::Hardware::midiEnabled() ? "Enabled" : "Disabled",
		Webcam::enabled() ? "Enabled" : "Disabled",
		WebServer::enabled() ? "Enabled" : "Disabled",
		SpdLogger::newLineDec
	);
}
