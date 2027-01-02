#pragma once

#include "../util.hh"

#include <fmt/format.h>

#include <cmath>
#include <string>
#include <string_view>
#include <type_traits>


namespace screenpos_detail {
	float virtH();
	template <typename T>
	inline constexpr bool is_scalar_v =
	std::is_arithmetic_v<T> && !std::is_same_v<std::remove_cv_t<T>, bool>;
}

enum class CoordAxis {
	HORIZONTAL,
	VERTICAL
};

template<CoordAxis Axis>
struct ScreenPos {
	static constexpr CoordAxis OtherAxis =
		(Axis == CoordAxis::HORIZONTAL) ? CoordAxis::VERTICAL : CoordAxis::HORIZONTAL;

	constexpr ScreenPos() noexcept = default;
	constexpr ScreenPos(float v) noexcept : m_value(v) {}
	constexpr ScreenPos(double v) noexcept : m_value(static_cast<float>(v)) {}
	constexpr ScreenPos(const ScreenPos&) noexcept = default;
	constexpr ScreenPos(ScreenPos&&) noexcept = default;
	constexpr ScreenPos& operator=(const ScreenPos&) noexcept = default;
	constexpr ScreenPos& operator=(ScreenPos&&) noexcept = default;

	explicit constexpr ScreenPos(int v) noexcept : m_value(static_cast<float>(v)) {}
	explicit constexpr ScreenPos(unsigned v) noexcept : m_value(static_cast<float>(v)) {}
	explicit constexpr ScreenPos(ScreenPos<OtherAxis> const& other) noexcept
		: m_value(other.rawValue()) {}	

	constexpr float const& rawValue() const noexcept {
		return m_value;
	}
	float adjustedValue() const {
		if constexpr (Axis == CoordAxis::VERTICAL) {
			return m_value * screenpos_detail::virtH();
		} else {
			return m_value;
		}
	}

	// Unary
	constexpr ScreenPos operator+() const noexcept {
		return *this;
	}
	constexpr ScreenPos operator-() const noexcept {
		return ScreenPos(-m_value);
	}

	/// Compound assignment
	constexpr ScreenPos& operator+=(ScreenPos rhs) noexcept {
		m_value += rhs.rawValue();
		return *this;
	}
	constexpr ScreenPos& operator-=(ScreenPos rhs) noexcept {
		m_value -= rhs.rawValue();
		return *this;
	}
	
	template <typename T, std::enable_if_t<screenpos_detail::is_scalar_v<T>, int> = 0>
	constexpr ScreenPos& operator*=(T rhs) noexcept {
		m_value = static_cast<float>(m_value * rhs);
		return *this;
	}
	template <typename T, std::enable_if_t<screenpos_detail::is_scalar_v<T>, int> = 0>
	constexpr ScreenPos& operator/=(T rhs) noexcept {
		m_value = static_cast<float>(m_value / rhs);
		return *this;
	}
		
	// Symmetric scalar multiplication and division
	template <typename T, std::enable_if_t<screenpos_detail::is_scalar_v<T>, int> = 0>
	friend constexpr ScreenPos operator*(ScreenPos lhs, T rhs) noexcept {
		return ScreenPos(static_cast<float>(lhs.m_value * rhs));
	}
	template <typename T, std::enable_if_t<screenpos_detail::is_scalar_v<T>, int> = 0>
	friend constexpr ScreenPos operator*(T lhs, ScreenPos rhs) noexcept {
		return ScreenPos(static_cast<float>(lhs * rhs.m_value));
	}
	template <typename T, std::enable_if_t<screenpos_detail::is_scalar_v<T>, int> = 0>
	friend constexpr ScreenPos operator/(ScreenPos lhs, T rhs) noexcept {
		return ScreenPos(static_cast<float>(lhs.m_value / rhs));
	}	
	/// Same-axis ratio returns a dimensionless float
	friend constexpr float operator/(ScreenPos lhs, ScreenPos rhs) noexcept {
		return lhs.m_value / rhs.m_value;
	}

	friend constexpr ScreenPos operator+(ScreenPos lhs, ScreenPos rhs) noexcept {
		return lhs += rhs;
	}
	friend constexpr ScreenPos operator-(ScreenPos lhs, ScreenPos rhs) noexcept {
		return lhs -= rhs;
	}

	/// Comparison
	friend bool operator==(ScreenPos const& lhs, ScreenPos const& rhs) noexcept {
		return almostEqual(lhs.m_value, rhs.m_value);
	}
	friend bool operator!=(ScreenPos const& lhs, ScreenPos const& rhs) noexcept {
		return !(lhs == rhs);
	}
	friend bool operator<(ScreenPos const& lhs, ScreenPos const& rhs) noexcept {
		return (!almostEqual(lhs.m_value, rhs.m_value) && lhs.m_value < rhs.m_value);
	}
	friend bool operator>(ScreenPos const& lhs, ScreenPos const& rhs) noexcept {
		return rhs < lhs;
	}
	friend bool operator<=(ScreenPos const& lhs, ScreenPos const& rhs) noexcept {
		return lhs.m_value < rhs.m_value || almostEqual(lhs.m_value, rhs.m_value);
	}
	friend bool operator>=(ScreenPos const& lhs, ScreenPos const& rhs) noexcept {
		return lhs.m_value > rhs.m_value || almostEqual(lhs.m_value, rhs.m_value);
	}

	friend ScreenPos abs(ScreenPos const& v) noexcept {
		return ScreenPos(std::fabs(v.m_value));
	}
	friend constexpr ScreenPos lerp(ScreenPos const& a, ScreenPos const& b, double t) noexcept {
		return ScreenPos(a.m_value + (b.m_value - a.m_value) * t);
	}
	
	friend double sin(ScreenPos const& v) noexcept {
		return std::sin(static_cast<double>(v.m_value));
	}
	friend double cos(ScreenPos const& v) noexcept {
		return std::cos(static_cast<double>(v.m_value));
	}
	friend bool isinf(ScreenPos v) noexcept {
		return std::isinf(v.m_value);
	}
	friend bool isfinite(ScreenPos v) noexcept {
		return std::isfinite(v.m_value);
	}	
	friend bool isnan(ScreenPos v) noexcept {
		return std::isnan(v.m_value);
	}
	private:
	float m_value = 0.0f;
};

template <typename T, CoordAxis Axis, std::enable_if_t<std::is_arithmetic_v<T>, int> = 0>
float operator/(T, ScreenPos<Axis>) = delete;

using XScreenPos = ScreenPos<CoordAxis::HORIZONTAL>;
using YScreenPos = ScreenPos<CoordAxis::VERTICAL>;

template<CoordAxis Axis>
struct fmt::formatter<ScreenPos<Axis>> : fmt::formatter<std::string_view> {
	template <typename FormatContext>
	auto format(ScreenPos<Axis> const& coord, FormatContext& ctx) const {
		return fmt::formatter<std::string_view>::format(
			fmt::format("{:.5f}(raw: {:.5f})", coord.adjustedValue(), coord.rawValue()),
			ctx
		);
	}
};