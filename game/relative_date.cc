#include "relative_date.hh"

#include "i18n.hh"

#include <fmt/chrono.h>
#include <fmt/format.h>
#include <unicode/dtptngen.h>
#include <unicode/smpdtfmt.h>

#include <memory>

namespace {
	/// Days since 1970-01-01 of a date in the proleptic Gregorian calendar (Howard Hinnant's days_from_civil)
	long daysFromCivil(long year, unsigned month, unsigned day) {
		year -= month <= 2;
		long const era = (year >= 0 ? year : year - 399) / 400;
		auto const yearOfEra = static_cast<unsigned>(year - era * 400);
		unsigned const dayOfYear = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
		unsigned const dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
		return era * 146097 + static_cast<long>(dayOfEra) - 719468;
	}

	long dayNumber(std::tm const& tm) {
		return daysFromCivil(tm.tm_year + 1900L, static_cast<unsigned>(tm.tm_mon + 1), static_cast<unsigned>(tm.tm_mday));
	}

	long monthNumber(std::tm const& tm) {
		return (tm.tm_year + 1900L) * 12 + tm.tm_mon;
	}

	std::tm localTime(std::chrono::seconds unixtime) {
		auto const tt = static_cast<std::time_t>(unixtime.count());
		std::tm result{};
#ifdef _WIN32
		localtime_s(&result, &tt);
#else
		localtime_r(&tt, &result);
#endif
		return result;
	}

	/// The month's name ("October", or "October 2026" withYear), in the current language, from ICU's locale data
	std::string monthName(std::chrono::seconds unixtime, bool withYear) {
		UErrorCode status = U_ZERO_ERROR;
		icu::Locale locale = TranslationEngine::getIcuLocale();
		locale.setKeywordValue("calendar", "gregorian", status);  // e.g. Persian would otherwise default to its solar calendar
		std::unique_ptr<icu::DateTimePatternGenerator> generator(icu::DateTimePatternGenerator::createInstance(locale, status));
		if (U_SUCCESS(status)) {
			// "LLLL" is the month's name standing alone (nominative, e.g. Polish "październik"); "yMMMM" lets the locale order month and year
			icu::UnicodeString const pattern = generator->getBestPattern(icu::UnicodeString(withYear ? "yMMMM" : "LLLL"), status);
			icu::SimpleDateFormat format(pattern, locale, status);
			if (U_SUCCESS(status)) {
				icu::UnicodeString formatted;
				format.format(static_cast<UDate>(unixtime.count()) * 1000.0, formatted);
				std::string result;
				return formatted.toUTF8String(result);
			}
		}
		std::tm const tm = localTime(unixtime);
		return withYear ? fmt::format("{:%B %Y}", tm) : fmt::format("{:%B}", tm);
	}
}

RelativeDate classifyRelativeDate(std::tm const& then, std::tm const& now, std::chrono::seconds elapsed) {
	using Kind = RelativeDate::Kind;
	if (elapsed < std::chrono::minutes(10)) return {Kind::JustNow};  // e.g. the scores of the song just sung
	long const days = dayNumber(now) - dayNumber(then);
	if (days <= 0) return {Kind::Today};
	if (days == 1) return {Kind::Yesterday};
	if (days < 7) return {Kind::DaysAgo, static_cast<int>(days)};
	if (days < 14) return {Kind::LastWeek};
	if (days < 32) return {Kind::WeeksAgo, static_cast<int>(days / 7)};
	// More than 31 days is always before the current calendar month (two days in one month are at most 30 apart)
	long const months = monthNumber(now) - monthNumber(then);
	if (months <= 1) return {Kind::LastMonth};
	if (months < 12) return {Kind::MonthName};  // a month name alone is never this month, so it cannot be ambiguous
	return {Kind::MonthAndYear};
}

std::string relativeDate(std::chrono::seconds unixtime, std::chrono::seconds now) {
	return relativeDateText(classifyRelativeDate(localTime(unixtime), localTime(now), now - unixtime), unixtime);
}

std::string relativeDateText(RelativeDate const& relative, std::chrono::seconds unixtime) {
	using Kind = RelativeDate::Kind;
	switch (relative.kind) {
		case Kind::JustNow: return _("just now");
		case Kind::Today: return _("today");
		case Kind::Yesterday: return _("yesterday");
		// TRANSLATORS: {0} is a number of days, 2 to 6 (one day ago is shown as "yesterday")
		case Kind::DaysAgo: return fmt::format(fmt::runtime(_n("{0} day ago", "{0} days ago", relative.count)), relative.count);
		// TRANSLATORS: 7 to 13 days ago
		case Kind::LastWeek: return _("last week");
		// TRANSLATORS: {0} is a number of weeks, 2 to 4
		case Kind::WeeksAgo: return fmt::format(fmt::runtime(_n("{0} week ago", "{0} weeks ago", relative.count)), relative.count);
		// TRANSLATORS: more than 31 days ago, in the previous calendar month
		case Kind::LastMonth: return _("last month");
		case Kind::MonthName: return monthName(unixtime, false);
		case Kind::MonthAndYear: return monthName(unixtime, true);
	}
	return {};
}
