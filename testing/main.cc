#include "../game/fs.hh"
#include "../game/log.hh"

#include <gtest/gtest.h>

#include <string>
#include <system_error>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace {
	int processId() {
#ifdef _WIN32
		return _getpid();
#else
		return static_cast<int>(getpid());
#endif
	}
}

int main(int argc, char** argv) {
	// The tests write their log files to the current folder, and ctest runs each test as a process of its own,
	// all in the same folder. Run in parallel (ctest -j), they rotated each other's logs and crashed, so every
	// process logs in a folder of its own. It is kept if a test fails or the process crashes, with the log in it.
	fs::path const startDir = fs::current_path();
	fs::path const logDir = startDir / "logs" / std::to_string(processId());
	fs::create_directories(logDir);
	fs::current_path(logDir);
	int result = 0;
	{
		SpdLogger spdLogger(spdlog::level::critical);
		testing::InitGoogleTest(&argc, argv);
		result = RUN_ALL_TESTS();
	}  // Closes the log files
	fs::current_path(startDir);
	if (result == 0) {
		std::error_code ec;
		fs::remove_all(logDir, ec);  // Not worth failing the run for
	}
	return result;
}

#ifdef __MINGW32__
extern "C" {
int SDL_main(int argc, char* argv[]) {
	return 0;
}
}
#endif
