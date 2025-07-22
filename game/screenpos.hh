#pragma once

#include "graphic/window.hh"

#include <fmt/format.h>

enum class CoordAxis {
	HORIZONTAL,
	VERTICAL
};

template<CoordAxis Axis>
struct ScreenPos {
	ScreenPos() : m_value(0.0f) {}
	ScreenPos(float v) : m_value(v) {}
	ScreenPos(ScreenPos const& other) : m_value(other.rawValue()) {}
	explicit ScreenPos(double v) : m_value(static_cast<float>(v)) {}
	explicit ScreenPos(int v) : m_value(static_cast<float>(v)) {}
	explicit ScreenPos(unsigned v) : m_value(static_cast<float>(v)) {}
	

	float const& rawValue() const { return m_value; }
	float& rawValue() { return m_value; }

	float adjustedValue() const {
		switch (Axis) {
		case CoordAxis::VERTICAL:
			
			return m_value * Window::virtH();
		default:
			return m_value;
		}
	}
	operator float() const {
		return adjustedValue();
	}
	/// Comparison
	friend bool operator==(ScreenPos const& lhs, ScreenPos const& rhs) {
		return floatingEqual(lhs.rawValue(), rhs.rawValue());
	}
	friend bool operator!=(ScreenPos const& lhs, ScreenPos const& rhs) {
		return !(lhs == rhs);
	}
	friend bool operator<(ScreenPos const& lhs, ScreenPos const& rhs) {
		return (!floatingEqual(lhs.rawValue(), rhs.rawValue()) && lhs.rawValue() < rhs.rawValue());
	}
	friend bool operator>(ScreenPos const& lhs, ScreenPos const& rhs) {
		return (!floatingEqual(lhs.rawValue(), rhs.rawValue()) && lhs.rawValue() > rhs.rawValue());
	}
	
	/// Assignment
	ScreenPos& operator =(float rhs) { 
		m_value = rhs;
		return *this;
	}
	ScreenPos& operator =(ScreenPos const& rhs) { 
		m_value = rhs.rawValue();
		return *this;
	}

	/// Componound Assignment
	ScreenPos& operator +=(const float rhs) {
		m_value = rawValue() + rhs;
		return *this;
	}
	ScreenPos& operator -=(const float rhs) {
		m_value = rawValue() - rhs;
		return *this;
	}
	ScreenPos& operator *=(const float rhs) {
		m_value = rawValue() * rhs;
		return *this;
	}
	ScreenPos& operator /=(const float rhs) {
		m_value = rawValue() / rhs;
		return *this;
	}
	// Casting to ScreenPos& to avoid operator float() being called and fucking everything up.
	ScreenPos& operator +=(ScreenPos const& other) {
		return (ScreenPos&)(*this)+=other.rawValue();
	}
	ScreenPos& operator -=(ScreenPos const& other) {
	return (ScreenPos&)(*this)-=other.rawValue();
	}
	ScreenPos& operator *=(ScreenPos const& other) {
		return (ScreenPos&)(*this)*=other.rawValue();
	}
	ScreenPos& operator /=(ScreenPos const& other) {
		return (ScreenPos&)(*this)/=other.rawValue();
	}

	/// Arithmetic
	const ScreenPos operator +(const float rhs) const {
		return ScreenPos(*this)+=rhs;
	}
	const ScreenPos operator -(const float rhs) const {
		return ScreenPos(*this)-=rhs;
	}
	const ScreenPos operator *(const float rhs) const {
		return ScreenPos(*this)*=rhs;
	}
	const ScreenPos operator /(const float rhs) const {
		return ScreenPos(*this)/=rhs;
	}

	const ScreenPos operator +(ScreenPos const& other) const {
		return ScreenPos(*this)+=other;
	}
	const ScreenPos operator -(ScreenPos const& other) const {
		return ScreenPos(*this)-=other;
	}
	const ScreenPos operator *(ScreenPos const& other) const {
		return ScreenPos(*this)*=other;
	}
	const ScreenPos operator /(ScreenPos const& other) const {
		return ScreenPos(*this)/=other;
	}

// 	friend const ScreenPos operator+(const float lhs, ScreenPos const& rhs) {
// 		return ScreenPos(lhs + rhs.rawValue());
// 	}
// 	
// 	friend const ScreenPos operator-(const float lhs, ScreenPos const& rhs) {
// 		return ScreenPos(lhs - rhs.rawValue());
// 	}
// 	
// 	friend const ScreenPos operator*(const float lhs, ScreenPos const& rhs) {
// 		return ScreenPos(lhs * rhs.rawValue());
// 	}
// 	friend const ScreenPos operator/(const float lhs, ScreenPos const& rhs) {
// 		return ScreenPos(lhs / rhs.rawValue());
// 	}
	
	private:
	float m_value;
};

template <CoordAxis Axis>
float operator+(const float lhs, ScreenPos<Axis> const& rhs) {
	return lhs+rhs.rawValue();
}
template <CoordAxis Axis>
float operator-(const float lhs, ScreenPos<Axis> const& rhs) {
	return lhs-rhs.rawValue();
}
template <CoordAxis Axis>
float operator*(const float lhs, ScreenPos<Axis> const& rhs) {
	return lhs*rhs.rawValue();
}
template <CoordAxis Axis>
float operator/(const float lhs, ScreenPos<Axis> const& rhs) {
	return lhs / rhs.rawValue();
}
		
using XScreenPos = ScreenPos<CoordAxis::HORIZONTAL>;
using YScreenPos = ScreenPos<CoordAxis::VERTICAL>;


template<CoordAxis Axis>
struct fmt::formatter<ScreenPos<Axis>> : fmt::formatter<std::string> {
	auto format(ScreenPos<Axis> coord, format_context &ctx) const -> decltype(ctx.out()) {
		return format_to(ctx.out(), "{:.5f}(raw: {:.5f})", coord.adjustedValue(), coord.rawValue());
	}
};