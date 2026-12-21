#pragma once

#include "logger_subsystem.hh"

#include <fmt/format.h>

#include <memory>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

using namespace std::string_view_literals;

// Must be defined before any spdlog header is included (spdlog/common.h reads it).
#define SPDLOG_LEVEL_NAMES { "TRACE"sv, "DEBUG"sv, "INFO"sv, "NOTICE"sv, "WARNING"sv, "ERROR"sv, "OFF"sv }

// Only the level enum: the loggers and sinks are used in log.cc only, so that the rest of
// the code doesn't compile spdlog (header-only, slow to compile) again and again.
#include <spdlog/common.h>

namespace spdlog { class logger; }

using LoggerPtr = std::shared_ptr<spdlog::logger>;

template<>
struct fmt::formatter<LogSystem> : fmt::formatter<std::string> {
	auto format(LogSystem subsystem, format_context &ctx) const -> decltype(ctx.out())
	{
		return fmt::format_to(ctx.out(), "{}", subsystem.toString());
	}
};

struct StderrGrabber;

class SpdLogger {
  public:
	SpdLogger(spdlog::level::level_enum const& consoleLevel = spdlog::level::info);
	~SpdLogger();

	// A format string and its arguments, checked at compile time, like spdlog's own log().
	template <typename... Args>
	static void log(LogSystem::Values subsystem, spdlog::level::level_enum level, fmt::format_string<Args...> format, Args &&...args) {
#if FMT_VERSION >= 100000  // format_string::get() is new in fmt 10
		vlog(subsystem, level, format.get(), fmt::make_format_args(args...));
#else
		vlog(subsystem, level, format, fmt::make_format_args(args...));
#endif
	}
	// A single message (or value), printed as is, like spdlog's own log().
	template <typename T>
	static void log(LogSystem::Values subsystem, spdlog::level::level_enum level, T const& message) {
		vlog(subsystem, level, "{}", fmt::make_format_args(message));
	}

	static void toggleProfilerLogger();

	// Each level takes either a format string checked at compile time and its arguments, or a
	// single message. A format string only known at runtime goes in fmt::runtime().
	template <typename... Args>
	static void error(LogSystem::Values subsystem, fmt::format_string<Args...> format, Args &&...args) { log(subsystem, spdlog::level::critical, format, std::forward<Args>(args)...); }
	template <typename T>
	static void error(LogSystem::Values subsystem, T const& message) { log(subsystem, spdlog::level::critical, message); }

	// For convenience, let's use both.
	template <typename... Args>
	static void warn(LogSystem::Values subsystem, fmt::format_string<Args...> format, Args &&...args) { log(subsystem, spdlog::level::err, format, std::forward<Args>(args)...); }
	template <typename T>
	static void warn(LogSystem::Values subsystem, T const& message) { log(subsystem, spdlog::level::err, message); }

	template <typename... Args>
	static void warning(LogSystem::Values subsystem, fmt::format_string<Args...> format, Args &&...args) { log(subsystem, spdlog::level::err, format, std::forward<Args>(args)...); }
	template <typename T>
	static void warning(LogSystem::Values subsystem, T const& message) { log(subsystem, spdlog::level::err, message); }

	template <typename... Args>
	static void notice(LogSystem::Values subsystem, fmt::format_string<Args...> format, Args &&...args) { log(subsystem, spdlog::level::warn, format, std::forward<Args>(args)...); }
	template <typename T>
	static void notice(LogSystem::Values subsystem, T const& message) { log(subsystem, spdlog::level::warn, message); }

	template <typename... Args>
	static void info(LogSystem::Values subsystem, fmt::format_string<Args...> format, Args &&...args) { log(subsystem, spdlog::level::info, format, std::forward<Args>(args)...); }
	template <typename T>
	static void info(LogSystem::Values subsystem, T const& message) { log(subsystem, spdlog::level::info, message); }

	template <typename... Args>
	static void debug(LogSystem::Values subsystem, fmt::format_string<Args...> format, Args &&...args) { log(subsystem, spdlog::level::debug, format, std::forward<Args>(args)...); }
	template <typename T>
	static void debug(LogSystem::Values subsystem, T const& message) { log(subsystem, spdlog::level::debug, message); }

	template <typename... Args>
	static void trace(LogSystem::Values subsystem, fmt::format_string<Args...> format, Args &&...args) { log(subsystem, spdlog::level::trace, format, std::forward<Args>(args)...); }
	template <typename T>
	static void trace(LogSystem::Values subsystem, T const& message) { log(subsystem, spdlog::level::trace, message); }

	static bool initialized() { return m_defaultLogger != nullptr; }

	inline static const std::string newLineDec = "             └---"; // new line decorator.
  private:
	inline static const std::string formatString{"[%T]:::%^%n / %l%$::: %v"};
	static std::unordered_map<LogSystem, LoggerPtr> builtLoggers;
	static LoggerPtr getLogger(LogSystem::Values const& loggerName);
	static std::shared_mutex m_LoggerRegistryMutex;
	static LoggerPtr m_defaultLogger;
	static LoggerPtr m_ProfilerLogger;
	static void vlog(LogSystem::Values subsystem, spdlog::level::level_enum level, fmt::string_view format, fmt::format_args args);
	static void writeLogHeader(spdlog::filename_t filename, std::FILE* fd, std::string header);
	static void initializeSinks(spdlog::level::level_enum const& consoleLevel = spdlog::level::info);
	static LoggerPtr constructLogger(const LogSystem system);
	static std::unique_ptr<StderrGrabber> grabber;
	/// Point to the log file and flush the logs
	static void finish();
	/// At exit(), when ~SpdLogger has not run: a library ended the program (Xlib does on an X error)
	static void onExit();

};
