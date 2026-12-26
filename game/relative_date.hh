#pragma once

#include <chrono>
#include <ctime>
#include <string>

/// How long ago something happened, as the wording to show for it, before translation
struct RelativeDate {
	enum class Kind {
		JustNow,      ///< less than 10 minutes ago (or in the future)
		Today,        ///< earlier on the same calendar day
		Yesterday,    ///< the calendar day before
		DaysAgo,      ///< 2 to 6 days ago: count is the number of days
		LastWeek,     ///< 7 to 13 days ago
		WeeksAgo,     ///< 14 to 31 days ago: count is the number of whole weeks, 2 to 4
		LastMonth,    ///< more than 31 days ago, in the previous calendar month
		MonthName,    ///< 2 to 11 calendar months back: show the month's name
		MonthAndYear  ///< 12 or more calendar months back: show the month's name and the year
	};
	Kind kind;
	int count = 0;

	bool operator==(RelativeDate const& other) const { return kind == other.kind && count == other.count; }
};

/// Pick the wording for a moment, from the calendar fields (local time) of then and now and the time elapsed between them.
RelativeDate classifyRelativeDate(std::tm const& then, std::tm const& now, std::chrono::seconds elapsed);

/// The words for a RelativeDate in the current language; unixtime is needed only for the month's name
std::string relativeDateText(RelativeDate const& relative, std::chrono::seconds unixtime);

/// How long ago unixtime was, relative to now, in words in the current language: "just now", "today", "yesterday",
/// "3 days ago", "last week", "2 weeks ago", "last month", "October" or "October 2026". Uses local time.
std::string relativeDate(std::chrono::seconds unixtime, std::chrono::seconds now);
