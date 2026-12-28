#include "common.hh"

#include "game/remote/RemoteControl.hh"

#include <string>

TEST(RemoteControl, RejectsMalformedAndMistypedCommands) {
	RemoteControl remote;
	EXPECT_EQ(remote.submit("{not-json").status, 400);
	EXPECT_EQ(remote.submit(R"({"type":1})").status, 400);
	EXPECT_EQ(remote.submit(R"({"type":"navigate","action":3})").status, 400);
	EXPECT_EQ(remote.submit(R"({"type":"navigate","action":"unknown"})").status, 400);
}

TEST(RemoteControl, QueuesValidCommandsForMainThreadProcessing) {
	RemoteControl remote;
	auto const result = remote.submit(R"({"type":"navigate","action":"start"})");
	ASSERT_TRUE(result.accepted);
	EXPECT_EQ(result.status, 202);

	bool processed = false;
	remote.process([&processed](RemoteCommand const& command) {
		processed = true;
		EXPECT_EQ(command.type, RemoteCommandType::NAVIGATE);
		EXPECT_EQ(command.action, "start");
	});
	EXPECT_TRUE(processed);
}

TEST(RemoteControl, AcceptsScreenshotCaptureCommand) {
	RemoteControl remote;
	auto const result = remote.submit(R"({"type":"screenshot","action":"capture"})");
	ASSERT_TRUE(result.accepted);

	remote.process([](RemoteCommand const& command) {
		EXPECT_EQ(command.type, RemoteCommandType::SCREENSHOT);
		EXPECT_EQ(command.action, "capture");
	});
	EXPECT_EQ(remote.submit(R"({"type":"screenshot","action":"unknown"})").status, 400);
}

TEST(RemoteControl, BlocksDnsRebindingHostsAndOrigins) {
	std::vector<std::string> const allowedHosts;
	EXPECT_TRUE(remoteRequestAllowed(
		"192.168.1.20:8010",
		"http://192.168.1.20:8010",
		"192.168.1.20",
		8010,
		allowedHosts));
	EXPECT_TRUE(remoteRequestAllowed("localhost:8010", "", "127.0.0.1", 8010, allowedHosts));

	EXPECT_FALSE(remoteRequestAllowed(
		"attacker.example:8010",
		"http://attacker.example:8010",
		"192.168.1.20",
		8010,
		allowedHosts));
	EXPECT_FALSE(remoteRequestAllowed(
		"192.168.1.20:8010",
		"http://attacker.example:8010",
		"192.168.1.20",
		8010,
		allowedHosts));
	EXPECT_FALSE(remoteRequestAllowed(
		"192.168.1.20:8010",
		"null",
		"192.168.1.20",
		8010,
		allowedHosts));
}

TEST(RemoteControl, AllowsOnlyExactConfiguredHostnames) {
	std::vector<std::string> const allowedHosts{"performous.home.arpa"};
	EXPECT_TRUE(remoteRequestAllowed(
		"PERFORMOUS.HOME.ARPA:8010",
		"http://performous.home.arpa:8010",
		"192.168.1.20",
		8010,
		allowedHosts));
	EXPECT_FALSE(remoteRequestAllowed(
		"evil.performous.home.arpa:8010",
		"http://evil.performous.home.arpa:8010",
		"192.168.1.20",
		8010,
		allowedHosts));
	EXPECT_FALSE(remoteRequestAllowed("performous.home.arpa:8011", "", "192.168.1.20", 8010, allowedHosts));
}

TEST(RemoteControl, DetectsStaleStateVersions) {
	RemoteControl remote;
	remote.updateSnapshot({{"screen", "Intro"}});
	auto const version = remote.stateVersion();

	auto const accepted = remote.submit(nlohmann::json{
		{"type", "screen"},
		{"action", "songs"},
		{"stateVersion", version},
	}.dump());
	EXPECT_TRUE(accepted.accepted);

	remote.updateSnapshot({{"screen", "Songs"}});
	EXPECT_EQ(remote.submit(nlohmann::json{
		{"type", "navigate"},
		{"action", "start"},
		{"stateVersion", version},
	}.dump()).status, 409);
}

TEST(RemoteControl, LeavesStateVersionUnchangedForIdenticalSnapshots) {
	RemoteControl remote;
	remote.updateSnapshot({{"screen", "Songs"}, {"paused", false}});
	auto const version = remote.stateVersion();
	remote.updateSnapshot({{"screen", "Songs"}, {"paused", false}});

	EXPECT_EQ(remote.stateVersion(), version);
	EXPECT_EQ(remote.snapshot()["stateVersion"], version);
}

TEST(RemoteControl, LimitsQueueAndRequestSize) {
	RemoteControl remote;
	for (int i = 0; i < 64; ++i) {
		EXPECT_TRUE(remote.submit(R"({"type":"volume","action":"up"})").accepted);
	}
	EXPECT_EQ(remote.submit(R"({"type":"volume","action":"down"})").status, 429);
	EXPECT_EQ(remote.submit(std::string(8 * 1024 + 1, 'x')).status, 413);
}
