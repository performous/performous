#include "common.hh"

#include "game/configuration.hh"
#include "game/fs.hh"
#include "game/log.hh"
#include "game/util.hh"

#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/dist_sink.h>
#include <spdlog/spdlog.h>

#include <chrono>
#include <condition_variable>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <variant>

void readConfigXML(fs::path const& file, unsigned mode);  // In configuration.cc, but not in its header

namespace {
	/// Waits for a log message, and tells its level. Logging is asynchronous, so the message arrives from another thread.
	class LogWatcher: public spdlog::sinks::base_sink<std::mutex> {
	public:
		explicit LogWatcher(std::string text): m_text(std::move(text)) {}
		/// Level of the first message that contains the text, or nothing if there was none in time
		std::optional<spdlog::level::level_enum> wait() {
			std::unique_lock<std::mutex> l(m_levelMutex);
			m_cond.wait_for(l, std::chrono::seconds(10), [this] { return m_level.has_value(); });
			return m_level;
		}

	protected:
		void sink_it_(spdlog::details::log_msg const& msg) override {
			if (std::string(msg.payload.data(), msg.payload.size()).find(m_text) == std::string::npos) return;
			std::lock_guard<std::mutex> l(m_levelMutex);
			if (!m_level) m_level = msg.level;
			m_cond.notify_all();
		}
		void flush_() override {}

	private:
		std::string const m_text;
		std::mutex m_levelMutex;
		std::condition_variable m_cond;
		std::optional<spdlog::level::level_enum> m_level;
	};

	// SpdLogger::notice() and SpdLogger::error() use these spdlog levels
	constexpr auto noticeLevel = spdlog::level::warn;
	constexpr auto errorLevel = spdlog::level::critical;

	constexpr unsigned schemaMode = 0;
	constexpr unsigned systemMode = 1;
	constexpr unsigned userMode = 2;

	struct UnitTest_Configuration: public testing::Test {
		void SetUp() override {
			config.swap(m_savedConfig);
			configMenu.swap(m_savedMenu);
			// ctest can run the tests in parallel, so each one has its own folder
			m_dir = fs::temp_directory_path() / (std::string("performous_configuration_") + testing::UnitTest::GetInstance()->current_test_info()->name());
			fs::remove_all(m_dir);
			fs::create_directories(m_dir);
		}
		void TearDown() override {
			config.swap(m_savedConfig);
			configMenu.swap(m_savedMenu);
			std::error_code ec;
			fs::remove_all(m_dir, ec);
		}

		void readFile(std::string const& content, unsigned mode) {
			std::ofstream(configFile()) << content;
			readConfigXML(configFile(), mode);
		}
		void read(std::string const& entries, unsigned mode) {
			readFile("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<performous>" + entries + "</performous>\n", mode);
		}
		/// Read a schema with one item of each simple type
		void readSchema() {
			read(R"(
				<entry name="test/bool" type="bool" value="true"/>
				<entry name="test/int" type="int" value="5"><limits min="0" max="10" step="1"/></entry>
				<entry name="test/uint" type="uint" value="5"><limits min="1" max="10" step="1"/></entry>
				<entry name="test/float" type="float" value="0.5"><limits min="0" max="1" step="0.1"/></entry>
				<entry name="test/enum" type="uint" value="1"><limits><enum>A</enum><enum>B</enum><enum>C</enum></limits></entry>
				<entry name="test/string" type="string"><stringvalue>default</stringvalue></entry>
			)", schemaMode);
		}
		void expectDefaults() {
			EXPECT_TRUE(config.at("test/bool").b());
			EXPECT_EQ(5, config.at("test/int").i());
			EXPECT_EQ(5, config.at("test/uint").ui());
			EXPECT_FLOAT_EQ(0.5f, config.at("test/float").f());
			EXPECT_EQ("B", config.at("test/enum").getEnumName());
			EXPECT_EQ("default", config.at("test/string").s());
		}
		/// Read a config with a bad value, and return the level of the message about its backup
		std::optional<spdlog::level::level_enum> readBadConfig(unsigned mode) {
			readSchema();
			auto const watcher = std::make_shared<LogWatcher>("a copy of the bad");
			auto const sink = std::dynamic_pointer_cast<spdlog::sinks::dist_sink_mt>(spdlog::default_logger()->sinks().at(0));
			if (!sink) throw std::logic_error("The default logger has no dist_sink");
			sink->add_sink(watcher);
			read(R"(<entry name="test/int" type="int" value="abc"/>)", mode);
			auto const level = watcher->wait();
			sink->remove_sink(watcher);
			return level;
		}
		/// Make it impossible to write the backup. A folder in its place also stops root, unlike file permissions.
		void blockBackup() { fs::create_directories(backupFile()); }

		fs::path configFile() const { return m_dir / "config.xml"; }
		fs::path backupFile() const { return m_dir / "config.xml.bad"; }

	private:
		fs::path m_dir;
		Config m_savedConfig;
		ConfigMenu m_savedMenu;
	};
}

TEST_F(UnitTest_Configuration, intWithoutMinAndMaxCanBeStepped) {
	read(R"(<entry name="test/int" type="int" value="0"><limits step="8"/></entry>)", schemaMode);
	auto& item = config.at("test/int");

	EXPECT_EQ(std::numeric_limits<int>::lowest(), std::get<int>(item.m_min));
	EXPECT_EQ(std::numeric_limits<int>::max(), std::get<int>(item.m_max));
	--item;
	EXPECT_EQ(-8, item.i());
	++item;
	++item;
	EXPECT_EQ(8, item.i());
}

TEST_F(UnitTest_Configuration, uintWithoutMinAndMaxCanBeStepped) {
	read(R"(<entry name="test/uint" type="uint" value="1"><limits step="1"/></entry>)", schemaMode);
	auto& item = config.at("test/uint");

	EXPECT_EQ(std::numeric_limits<unsigned short>::max(), std::get<unsigned short>(item.m_max));
	++item;
	EXPECT_EQ(2, item.ui());
	--item;
	--item;
	--item;
	EXPECT_EQ(0, item.ui());
}

TEST_F(UnitTest_Configuration, floatWithoutMinAndMaxCanBeStepped) {
	read(R"(<entry name="test/float" type="float" value="0"><limits step="0.5"/></entry>)", schemaMode);
	auto& item = config.at("test/float");

	--item;  // numeric_limits<float>::min() would be the smallest positive value, and stop this
	EXPECT_FLOAT_EQ(-0.5f, item.f());
	++item;
	++item;
	EXPECT_FLOAT_EQ(0.5f, item.f());
}

TEST_F(UnitTest_Configuration, onlyTheMissingLimitGetsADefault) {
	read(R"(<entry name="test/int" type="int" value="0"><limits min="0" step="1"/></entry>)", schemaMode);
	auto& item = config.at("test/int");

	EXPECT_EQ(std::numeric_limits<int>::max(), std::get<int>(item.m_max));
	--item;
	EXPECT_EQ(0, item.i());
	++item;
	EXPECT_EQ(1, item.i());
}

TEST_F(UnitTest_Configuration, enumKeepsTheLimitsOfItsOptions) {
	read(R"(<entry name="test/enum" type="uint" value="1"><limits><enum>A</enum><enum>B</enum><enum>C</enum></limits></entry>)", schemaMode);
	auto& item = config.at("test/enum");

	++item;
	++item;
	EXPECT_EQ("C", item.getEnumName());
}

TEST_F(UnitTest_Configuration, badSystemConfigIsBackedUp) {
	EXPECT_EQ(noticeLevel, readBadConfig(systemMode));
	EXPECT_TRUE(fs::is_regular_file(backupFile()));
	EXPECT_EQ(5, config.at("test/int").i());
}

TEST_F(UnitTest_Configuration, failedSystemConfigBackupIsANotice) {
	blockBackup();
	EXPECT_EQ(noticeLevel, readBadConfig(systemMode));
	EXPECT_FALSE(fs::is_regular_file(backupFile()));
	EXPECT_EQ(5, config.at("test/int").i());
}

TEST_F(UnitTest_Configuration, failedUserConfigBackupIsAnError) {
	blockBackup();
	EXPECT_EQ(errorLevel, readBadConfig(userMode));
	EXPECT_FALSE(fs::is_regular_file(backupFile()));
	EXPECT_EQ(5, config.at("test/int").i());
}

TEST_F(UnitTest_Configuration, goodValuesAreLoadedWithoutABackup) {
	readSchema();
	read(R"(
		<entry name="test/bool" type="bool" value="false"/>
		<entry name="test/int" type="int" value="7"/>
		<entry name="test/uint" type="uint" value="8"/>
		<entry name="test/float" type="float" value="0.25"/>
		<entry name="test/enum" type="uint" value="2"/>
		<entry name="test/string" type="string"><stringvalue>text</stringvalue></entry>
	)", userMode);

	EXPECT_FALSE(config.at("test/bool").b());
	EXPECT_EQ(7, config.at("test/int").i());
	EXPECT_EQ(8, config.at("test/uint").ui());
	EXPECT_FLOAT_EQ(0.25f, config.at("test/float").f());
	EXPECT_EQ("C", config.at("test/enum").getEnumName());
	EXPECT_EQ("text", config.at("test/string").s());
	EXPECT_FALSE(fs::exists(backupFile()));
}

TEST_F(UnitTest_Configuration, badValuesUseTheDefault) {
	readSchema();
	read(R"(
		<entry name="test/bool" type="bool" value="maybe"/>
		<entry name="test/int" type="int" value="7abc"/>
		<entry name="test/uint" type="uint" value="true"/>
		<entry name="test/float" type="float" value="0.25xyz"/>
		<entry name="test/enum" type="bool" value="true"/>
	)", userMode);

	expectDefaults();
	EXPECT_TRUE(fs::is_regular_file(backupFile()));
}

TEST_F(UnitTest_Configuration, badValueDoesNotAffectTheOtherItems) {
	readSchema();
	read(R"(
		<entry name="test/int" type="int" value="abc"/>
		<entry name="test/uint" type="uint" value="8"/>
	)", userMode);

	EXPECT_EQ(5, config.at("test/int").i());
	EXPECT_EQ(8, config.at("test/uint").ui());
}

TEST_F(UnitTest_Configuration, badUserValueUsesTheSystemDefault) {
	readSchema();
	read(R"(<entry name="test/int" type="int" value="7"/>)", systemMode);
	read(R"(<entry name="test/int" type="int" value="abc"/>)", userMode);

	EXPECT_EQ(7, config.at("test/int").i());
}

TEST_F(UnitTest_Configuration, outOfRangeValuesAreClamped) {
	readSchema();
	read(R"(
		<entry name="test/int" type="int" value="-3"/>
		<entry name="test/uint" type="uint" value="65537"/>
		<entry name="test/float" type="float" value="1.5"/>
	)", userMode);

	EXPECT_EQ(0, config.at("test/int").i());
	EXPECT_EQ(10, config.at("test/uint").ui());  // Not 1, which is 65537 as an unsigned short
	EXPECT_FLOAT_EQ(1.0f, config.at("test/float").f());
	EXPECT_TRUE(fs::is_regular_file(backupFile()));
}

TEST_F(UnitTest_Configuration, brokenXMLUsesTheDefaults) {
	std::string const broken = R"(<performous><entry name="test/int" type="int" value="7"/><entry name=)";
	for (unsigned mode: { systemMode, userMode }) {
		config.clear();
		readSchema();
		fs::remove(backupFile());
		EXPECT_NO_THROW(readFile(broken, mode));
		expectDefaults();
		EXPECT_EQ(broken.size(), fs::file_size(backupFile()));
	}
}

TEST_F(UnitTest_Configuration, emptyFileUsesTheDefaults) {
	readSchema();
	EXPECT_NO_THROW(readFile("", userMode));
	expectDefaults();
}

TEST_F(UnitTest_Configuration, badSchemaThrows) {
	EXPECT_THROW(readFile("<performous><entry", schemaMode), std::runtime_error);
	EXPECT_THROW(read(R"(<entry name="test/int" type="int" value="abc"><limits min="0" max="10" step="1"/></entry>)", schemaMode), std::runtime_error);
}

TEST_F(UnitTest_Configuration, dateFormatShowsItsCodesAndAnExample) {
	read(R"(<entry name="game/datetime_format" type="option_list">
		<stringvalue>%Y-%m-%d</stringvalue><stringvalue>%~</stringvalue><stringvalue>%~ (%Y-%m-%d)</stringvalue>
		<stringvalue>%Y %!</stringvalue>
	</entry>)", schemaMode);
	auto& item = config.at("game/datetime_format");
	std::string const arrow = " \xe2\x86\x92 ";
	std::string const daysAgo = "3\xC2\xA0" "days\xC2\xA0" "ago";  // with no-break spaces
	auto const now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
	std::string const date = timeFormat(now - std::chrono::hours(3 * 24), "%Y-%m-%d");
	EXPECT_EQ("%Y-%m-%d" + arrow + date, item.getValue());
	item.select(1);
	EXPECT_EQ("%~" + arrow + daysAgo, item.getValue());
	item.select(2);
	EXPECT_EQ("%~ (%Y-%m-%d)" + arrow + daysAgo + " (" + date + ")", item.getValue());
	EXPECT_EQ("%~ (%Y-%m-%d)", item.so());  // the setting itself is unchanged
	item.select(3);
	EXPECT_EQ("%Y %!" + arrow + "Invalid Code", item.getValue());  // and no exception in the menu
}

namespace {
	std::string const optionListSchema = R"(<entry name="test/options" type="option_list">
		<stringvalue>A</stringvalue><stringvalue>B</stringvalue><stringvalue>C</stringvalue>
	</entry>)";
}

TEST_F(UnitTest_Configuration, savedOptionListGainsNewSchemaOptions) {
	read(optionListSchema, schemaMode);
	// Saved when the schema had only A and B, with B selected (the selected option is saved first)
	read(R"(<entry name="test/options" type="option_list"><stringvalue>B</stringvalue><stringvalue>A</stringvalue></entry>)", userMode);
	auto& item = config.at("test/options");
	EXPECT_EQ((ConfigItem::OptionList{"B", "A", "C"}), item.ol());
	EXPECT_EQ("B", item.so());
}

TEST_F(UnitTest_Configuration, savedOptionListKeepsOptionsTheSchemaLacks) {
	read(optionListSchema, schemaMode);
	// The player's own format, added to the file by hand
	read(R"(<entry name="test/options" type="option_list"><stringvalue>mine</stringvalue><stringvalue>A</stringvalue></entry>)", userMode);
	auto& item = config.at("test/options");
	EXPECT_EQ((ConfigItem::OptionList{"mine", "A", "B", "C"}), item.ol());
	EXPECT_EQ("mine", item.so());
}

TEST_F(UnitTest_Configuration, emptySavedOptionListGetsTheSchemaOptions) {
	read(optionListSchema, schemaMode);
	read(R"(<entry name="test/options" type="option_list"/>)", userMode);
	auto& item = config.at("test/options");
	EXPECT_EQ((ConfigItem::OptionList{"A", "B", "C"}), item.ol());
	EXPECT_EQ("A", item.so());
}

TEST_F(UnitTest_Configuration, savedStringListReplacesTheSchemaList) {
	// A string list is the player's own data, e.g. song folders: nothing is added to it
	read(R"(<entry name="test/strings" type="string_list"><stringvalue>schema</stringvalue></entry>)", schemaMode);
	read(R"(<entry name="test/strings" type="string_list"><stringvalue>saved</stringvalue></entry>)", userMode);
	EXPECT_EQ((ConfigItem::StringList{"saved"}), config.at("test/strings").sl());
}

TEST_F(UnitTest_Configuration, schemaLoadsMenuUiAndHiddenAttributes) {
	read(R"(
		<menu>
			<entry name="audio">
				<short>Audio</short>
				<long>Configure general audio settings.</long>
			</entry>
		</menu>
		<entry name="audio/latency" type="float" value="0.075">
			<ui unit=" ms" multiplier="1000" />
			<limits min="0.0" max="0.25" step="0.005" />
			<short>Suggested latency</short>
			<long>Hint for latency.</long>
		</entry>
		<entry name="audio/secret" type="bool" value="false" hidden="true">
			<short>Secret</short>
			<long>Hidden item.</long>
		</entry>
	)", schemaMode);
	ASSERT_EQ(configMenu.size(), 1u);
	EXPECT_EQ(configMenu[0].name, "audio");
	EXPECT_EQ(configMenu[0].shortDesc, "Audio");
	EXPECT_EQ(configMenu[0].longDesc, "Configure general audio settings.");
	ASSERT_EQ(configMenu[0].items.size(), 1u);
	EXPECT_EQ(configMenu[0].items[0], "audio/latency");
	auto const& latency = config.at("audio/latency");
	EXPECT_EQ(latency.getShortDesc(), "Suggested latency");
	EXPECT_EQ(latency.getLongDesc(), "Hint for latency.");
	EXPECT_EQ(latency.getValue(), "75 ms");
}
