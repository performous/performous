#pragma once

#include <memory>

class RemoteControl;

#ifdef USE_WEBSERVER
class RemoteControlServer {
public:
	explicit RemoteControlServer(RemoteControl& remote);
	~RemoteControlServer();

	static bool enabled();

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};
#else
class RemoteControlServer {
public:
	explicit RemoteControlServer(RemoteControl&) {}
	~RemoteControlServer() = default;
	static bool enabled() { return false; }
};
#endif
