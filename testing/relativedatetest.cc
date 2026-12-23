#include "common.hh"

#include "game/relative_date.hh"
#include "game/util.hh"

namespace {
	using Kind = RelativeDate::Kind;
	using namespace std::chrono_literals;

	std::tm date(int year, int month, int day, int hour = 12, int minute = 0) {
		std::tm tm{};
		tm.tm_year = year - 1900;
		tm.tm_mon = month - 1;
		tm.tm_mday = day;
		tm.tm_hour = hour;
		tm.tm_min = minute;
		return tm;
	}

	// The elapsed time is only consulted for "just now"; elsewhere a value of the right size is enough
	RelativeDate classify(std::tm const& then, std::tm const& now, std::chrono::seconds elapsed = 24h) {
		return classifyRelativeDate(then, now, elapsed);
	}

	std::chrono::seconds nowSeconds() {
		return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch());
	}
}

TEST(UnitTest_RelativeDate, justNow) {
	EXPECT_EQ(RelativeDate{Kind::JustNow}, classify(date(2026, 12, 14, 9, 0), date(2026, 12, 14, 9, 9), 9min));
	EXPECT_EQ(RelativeDate{Kind::Today}, classify(date(2026, 12, 14, 9, 0), date(2026, 12, 14, 9, 10), 10min));
	// Across midnight it is still "just now"
	EXPECT_EQ(RelativeDate{Kind::JustNow}, classify(date(2026, 12, 13, 23, 58), date(2026, 12, 14, 0, 3), 5min));
	// A time in the future (clock changed) is shown as "just now"
	EXPECT_EQ(RelativeDate{Kind::JustNow}, classify(date(2026, 12, 15), date(2026, 12, 14), -24h));
}

TEST(UnitTest_RelativeDate, todayAndYesterdayFollowTheCalendar) {
	EXPECT_EQ(RelativeDate{Kind::Today}, classify(date(2026, 12, 14, 0, 5), date(2026, 12, 14, 23, 55), 23h + 50min));
	EXPECT_EQ(RelativeDate{Kind::Yesterday}, classify(date(2026, 12, 13, 23, 0), date(2026, 12, 14, 9, 0), 10h));
	EXPECT_EQ(RelativeDate{Kind::Yesterday}, classify(date(2026, 12, 13, 0, 5), date(2026, 12, 14, 23, 55)));
	EXPECT_EQ(RelativeDate{Kind::Yesterday}, classify(date(2026, 12, 31), date(2027, 1, 1)));
	EXPECT_EQ(RelativeDate{Kind::Yesterday}, classify(date(2028, 2, 29), date(2028, 3, 1)));
}

TEST(UnitTest_RelativeDate, daysAndWeeks) {
	EXPECT_EQ((RelativeDate{Kind::DaysAgo, 2}), classify(date(2026, 12, 12), date(2026, 12, 14)));
	EXPECT_EQ((RelativeDate{Kind::DaysAgo, 6}), classify(date(2026, 12, 8), date(2026, 12, 14)));
	EXPECT_EQ(RelativeDate{Kind::LastWeek}, classify(date(2026, 12, 7), date(2026, 12, 14)));
	EXPECT_EQ(RelativeDate{Kind::LastWeek}, classify(date(2026, 12, 1), date(2026, 12, 14)));
	EXPECT_EQ((RelativeDate{Kind::WeeksAgo, 2}), classify(date(2026, 11, 30), date(2026, 12, 14)));
	EXPECT_EQ((RelativeDate{Kind::WeeksAgo, 3}), classify(date(2026, 11, 23), date(2026, 12, 14)));
	EXPECT_EQ((RelativeDate{Kind::WeeksAgo, 4}), classify(date(2026, 11, 16), date(2026, 12, 14)));
	EXPECT_EQ((RelativeDate{Kind::WeeksAgo, 4}), classify(date(2026, 11, 13), date(2026, 12, 14)));  // 31 days
	EXPECT_EQ((RelativeDate{Kind::WeeksAgo, 4}), classify(date(2026, 1, 1), date(2026, 2, 1)));  // 31 days
}

TEST(UnitTest_RelativeDate, months) {
	EXPECT_EQ(RelativeDate{Kind::LastMonth}, classify(date(2026, 11, 12), date(2026, 12, 14)));  // 32 days
	EXPECT_EQ(RelativeDate{Kind::LastMonth}, classify(date(2026, 1, 1), date(2026, 2, 2)));  // 32 days
	EXPECT_EQ(RelativeDate{Kind::LastMonth}, classify(date(2026, 11, 10), date(2026, 12, 14)));  // 34 days
	EXPECT_EQ(RelativeDate{Kind::LastMonth}, classify(date(2026, 11, 1), date(2026, 12, 31)));
	EXPECT_EQ(RelativeDate{Kind::LastMonth}, classify(date(2026, 12, 1), date(2027, 1, 31)));
	EXPECT_EQ(RelativeDate{Kind::MonthName}, classify(date(2026, 10, 13), date(2026, 12, 14)));
	EXPECT_EQ(RelativeDate{Kind::MonthName}, classify(date(2026, 1, 1), date(2026, 12, 31)));
	EXPECT_EQ(RelativeDate{Kind::MonthName}, classify(date(2026, 2, 28), date(2027, 1, 1)));
	// Twelve months back is the same month name as this month: give the year
	EXPECT_EQ(RelativeDate{Kind::MonthAndYear}, classify(date(2025, 12, 31), date(2026, 12, 1)));
	EXPECT_EQ(RelativeDate{Kind::MonthAndYear}, classify(date(2019, 6, 15), date(2026, 12, 14)));
}

TEST(UnitTest_RelativeDate, englishText) {
	// Untranslated, so the English source strings
	auto const now = nowSeconds();
	EXPECT_EQ("just now", relativeDate(now - 1min, now));
	// Mid-month at noon UTC: the same month in every time zone
	auto const october2026 = std::chrono::seconds(1792065600);  // 2026-10-15 12:00 UTC
	EXPECT_EQ("October", relativeDate(october2026, october2026 + 24h * 60));
	EXPECT_EQ("October 2026", relativeDate(october2026, october2026 + 24h * 400));
	EXPECT_EQ("3 days ago", relativeDate(october2026, october2026 + 24h * 3));
	EXPECT_EQ("2 weeks ago", relativeDate(october2026, october2026 + 24h * 15));
}

TEST(UnitTest_RelativeDate, timeFormatCode) {
	auto const now = nowSeconds();
	std::string const nbsp = "\xC2\xA0";
	EXPECT_EQ("just" + nbsp + "now", timeFormat(now, "%~"));
	EXPECT_EQ("[just" + nbsp + "now]", timeFormat(now, "[%~]"));
	EXPECT_EQ("just" + nbsp + "now " + timeFormat(now, "(%Y-%m-%d)"), timeFormat(now, "%~ (%Y-%m-%d)"));
	EXPECT_EQ("%~", timeFormat(now, "%%~"));  // an escaped percent sign is not the code
	EXPECT_EQ("%just" + nbsp + "now", timeFormat(now, "%%%~"));
}

TEST(UnitTest_RelativeDate, splitAtRelativeDateCode) {
	using Pieces = std::vector<std::string>;
	EXPECT_EQ((Pieces{"%Y-%m-%d"}), splitAtRelativeDateCode("%Y-%m-%d"));
	EXPECT_EQ((Pieces{"", ""}), splitAtRelativeDateCode("%~"));
	EXPECT_EQ((Pieces{"", " (%Y-%m-%d)"}), splitAtRelativeDateCode("%~ (%Y-%m-%d)"));
	EXPECT_EQ((Pieces{"[", "|", "]"}), splitAtRelativeDateCode("[%~|%~]"));
	EXPECT_EQ((Pieces{"%%~"}), splitAtRelativeDateCode("%%~"));
	EXPECT_EQ((Pieces{"%%", ""}), splitAtRelativeDateCode("%%%~"));
	EXPECT_EQ((Pieces{"100%"}), splitAtRelativeDateCode("100%"));  // a lone "%" at the end is left for fmt to judge
}
