#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <locale>
#include <random>
#include <string>
#include <type_traits>
#include <vector>

constexpr double TAU = 2.0 * 3.141592653589793238462643383279502884;  // https://tauday.com/tau-manifesto

/** Templated conversion functions for string to T, specializations defined in util.cc **/
template <typename T> T sconv(std::string const& s);

/** Limit val to range [min, max] **/
template <typename T> constexpr T clamp(T val, T min = 0, T max = 1) {
    return (val < min) ? min : (val > max) ? max : val;
}

// available wih c++20
namespace std {
    template<class Type, class Alloc, class Pred>
    constexpr typename std::vector<Type, Alloc>::size_type erase_if(std::vector<Type, Alloc>& c, Pred pred) {
        //		auto it = std::remove_if(c.begin(), c.end(), pred);
        //		auto r = std::distance(it, c.end());
        //		c.erase(it, c.end());
        //		return r;
        auto n = 0u;
        for (auto it = c.begin(); it != c.end();) {
            if (pred(*it)) {
                it = c.erase(it);
                ++n;
            }
            else
                ++it;
        }
        return n;
    }
}

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <sstream>
#include <type_traits>

template <typename T>
constexpr std::remove_cv_t<T> defaultTolerance() noexcept {
	using U = std::remove_cv_t<T>;
	// 4 * epsilon: ~4.7683716e-7f for float, ~8.8817842e-16 for double
	return U(4) * std::numeric_limits<U>::epsilon();
}

template <typename T>
constexpr bool almostEqual(T lhs, T rhs, std::remove_cv_t<T> abs_tol = defaultTolerance<T>()) {
	using U = std::remove_cv_t<T>;
	static_assert(
		std::is_floating_point_v<U>,
		"Called almostEqual on a non floating-point type."
	);

	if (lhs == rhs) return true;
	if (std::isnan(lhs) || std::isnan(rhs)) return false;
	if (!std::isfinite(lhs) || !std::isfinite(rhs) || !(abs_tol >= U(0))) return false;

	constexpr U rel_tol = defaultTolerance<U>();
	const U largest = std::max(std::abs(lhs), std::abs(rhs));
	const U max_diff = std::max(abs_tol, rel_tol * largest);

	// Guard against (lhs - rhs) overflow when operands have opposite signs
	if ((lhs < U(0)) != (rhs < U(0)) && largest > max_diff) return false;

	return std::abs(lhs - rhs) <= max_diff;
}

template <typename Numeric> struct MinMax {
    Numeric min, max;
    explicit MinMax(Numeric min = std::numeric_limits<Numeric>::min(), Numeric max = std::numeric_limits<Numeric>::max()) : min(min), max(max) {}
    bool matches(Numeric val) const { return val >= min && val <= max; }
};

/** A convenient way for getting NaNs **/
static inline constexpr double getNaN() { return std::numeric_limits<double>::quiet_NaN(); }

/** A convenient way for getting infs **/
static inline constexpr double getInf() { return std::numeric_limits<double>::infinity(); }

/** OpenGL smoothstep function **/
template <typename T> T smoothstep(T edge0, T edge1, T x) {
    x = clamp((x - edge0) / (edge1 - edge0));
    return x * x * (3 - 2 * x);
}

/** Convenience smoothstep wrapper with edges at 0 and 1 **/
template <typename T> T smoothstep(T x) { return smoothstep<T>(0, 1, x); }

std::string toLower(std::string const& s);
std::string toUpper(std::string const& s);
bool containsNoCase(std::string const& word, std::string const& part);

/** Symetric of lock_guard: release a lock in constructor and take it back in destructor */
template <class Lockable>
struct UnlockGuard {
    UnlockGuard(Lockable& m) : m_mutex(m) { m_mutex.unlock(); }
    ~UnlockGuard() { m_mutex.lock(); }

    UnlockGuard(const UnlockGuard&) = delete;
    UnlockGuard& operator=(const UnlockGuard&) = delete;

private:
    Lockable& m_mutex;
};

std::uint32_t stou(std::string const & str, size_t * idx = nullptr, int base = 10);
/// Format a time with strftime-style codes, plus Performous's own "%~": how long ago it was in words
/// ("just now", "3 days ago", "October"...), in local time, with no-break spaces so that it stays in one piece.
std::string timeFormat(std::chrono::seconds const& unixtime, std::string const& format, bool utc = false);
/// The parts of a time format either side of each "%~" code (so one more than the number of codes); a "%%" is left as it is
std::vector<std::string> splitAtRelativeDateCode(std::string const& format);
std::string replaceFirst(std::string const& s, std::string const& from, std::string const& toB);

bool isText(std::string const& s, size_t bytesToCheck = 32);

/** Templated conversion from strongly typed enums to the underlying type. **/
template <typename E>
constexpr auto to_underlying(E e) noexcept -> std::enable_if_t<std::is_enum<E>::value, std::underlying_type_t<E>> {
    return static_cast<std::underlying_type_t<E>>(e);
}

std::string toLower(std::string const&);
std::string toUpper(std::string const&);
std::string replace(std::string const&, char from, char to);
std::string& replace(std::string&, char from, char to);
std::string trim(std::string const&, std::locale const& = std::locale());
std::string& trim(std::string&, std::locale const& = std::locale());
std::string trimLeft(std::string const&, std::locale const& = std::locale());
std::string& trimLeft(std::string&, std::locale const& = std::locale());
std::string trimRight(std::string const&, std::locale const& = std::locale());
std::string& trimRight(std::string&, std::locale const& = std::locale());

template <typename R> struct reverse {
    reverse(R const& origin) : origin(origin) {}

    auto begin() const { return origin.rbegin(); }
    auto end() const { return origin.rend(); }

private:
    R const& origin;
};

template <typename R> struct make_iterator_range {
    make_iterator_range(R const& begin, R const& end) : begin_it(begin), end_it(end) {}

    auto begin() const { return begin_it; }
    auto end() const { return end_it; }

private:
    R const& begin_it;
    R const& end_it;
};

template <typename Type> Type random(Type const& min = std::numeric_limits<Type>::min(), Type const& max = std::numeric_limits<Type>::max()) {
    static std::random_device rd;
    //static std::mt19937 gen(rd());

    if constexpr (std::is_integral<Type>::value) {
        std::uniform_int_distribution<Type> dis(min, max);
        return dis(rd);
    }
    else {
        std::uniform_real_distribution<Type> dis(min, max);
        return dis(rd);
    }
}
