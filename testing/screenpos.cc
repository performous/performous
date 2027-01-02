#include "common.hh"

#include "game/graphic/screenpos.hh"
#include "game/graphic/window.hh"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <utility>

namespace test_traits {

	template <typename, typename, typename = void>
	struct is_addable : std::false_type {};
	template <typename A, typename B>
	struct is_addable<A, B, std::void_t<decltype(std::declval<A>() + std::declval<B>())>> : std::true_type {};

	template <typename, typename, typename = void>
	struct is_subtractable : std::false_type {};
	template <typename A, typename B>
	struct is_subtractable<A, B, std::void_t<decltype(std::declval<A>() - std::declval<B>())>> : std::true_type {};

	template <typename, typename, typename = void>
	struct is_multipliable : std::false_type {};
	template <typename A, typename B>
	struct is_multipliable<A, B, std::void_t<decltype(std::declval<A>() * std::declval<B>())>> : std::true_type {};

	template <typename, typename, typename = void>
	struct is_divisible : std::false_type {};
	template <typename A, typename B>
	struct is_divisible<A, B, std::void_t<decltype(std::declval<A>() / std::declval<B>())>> : std::true_type {};

	template <typename, typename, typename = void>
	struct is_eq_comparable : std::false_type {};
	template <typename A, typename B>
	struct is_eq_comparable<A, B, std::void_t<decltype(std::declval<A>() == std::declval<B>())>> : std::true_type {};

	template <typename T>
	auto genericSin(T v) {
		using std::sin;
		return sin(v);
	}

	template <typename T>
	auto genericCos(T v) {
		using std::cos;
		return cos(v);
	}
	template <typename T>
	bool genericIsNaN(T v) {
		using std::isnan;
		return isnan(v);
	}

	template <typename T>
	bool genericIsFinite(T v) {
		using std::isfinite;
		return isfinite(v);
	}
}

TEST(UnitTest_ScreenPos, CompileTimeTypeSafety) {
	// No implicit decay to float or double
	static_assert(!std::is_convertible_v<XScreenPos, float>);
	static_assert(!std::is_convertible_v<YScreenPos, float>);
	static_assert(!std::is_convertible_v<XScreenPos, double>);
	static_assert(!std::is_convertible_v<YScreenPos, double>);

	// Implicit construction from float/double, explicit from int/unsigned
	static_assert(std::is_convertible_v<float, YScreenPos>);
	static_assert(std::is_convertible_v<double, YScreenPos>);
	static_assert(!std::is_convertible_v<int, YScreenPos>);
	static_assert(!std::is_convertible_v<unsigned, YScreenPos>);
	static_assert(std::is_constructible_v<YScreenPos, int>);
	static_assert(std::is_constructible_v<YScreenPos, unsigned>);

	// Cross-axis conversion must be explicit (no silent swap or assignment)
	static_assert(!std::is_convertible_v<XScreenPos, YScreenPos>);
	static_assert(!std::is_convertible_v<YScreenPos, XScreenPos>);
	static_assert(!std::is_assignable_v<YScreenPos&, XScreenPos>);
	static_assert(!std::is_assignable_v<XScreenPos&, YScreenPos>);
	static_assert(std::is_constructible_v<YScreenPos, XScreenPos>);
	static_assert(std::is_constructible_v<XScreenPos, YScreenPos>);

	// Disallowed cross-axis and meaningless operations
	static_assert(!test_traits::is_addable<XScreenPos, YScreenPos>::value);
	static_assert(!test_traits::is_subtractable<XScreenPos, YScreenPos>::value);
	static_assert(!test_traits::is_eq_comparable<XScreenPos, YScreenPos>::value);
	static_assert(!test_traits::is_multipliable<YScreenPos, YScreenPos>::value);
	static_assert(!test_traits::is_multipliable<XScreenPos, YScreenPos>::value);
	static_assert(!test_traits::is_divisible<float, YScreenPos>::value);
	static_assert(!test_traits::is_divisible<XScreenPos, YScreenPos>::value);
	static_assert(!test_traits::is_divisible<YScreenPos, XScreenPos>::value);

	// Allowed same-axis division, yields float
	static_assert(std::is_same_v<decltype(std::declval<XScreenPos>() / std::declval<XScreenPos>()), float>);
	static_assert(std::is_same_v<decltype(std::declval<YScreenPos>() / std::declval<YScreenPos>()), float>);

	// Symmetric arithmetic preserves ScreenPos
	static_assert(std::is_same_v<decltype(0.5f + std::declval<YScreenPos>()), YScreenPos>);
	static_assert(std::is_same_v<decltype(0.5 - std::declval<YScreenPos>()), YScreenPos>);
	static_assert(std::is_same_v<decltype(2.0f * std::declval<YScreenPos>()), YScreenPos>);
	static_assert(std::is_same_v<decltype(std::declval<YScreenPos>() / 2.0f), YScreenPos>);

	// Raw operations remain usable in constexpr contexts
	constexpr YScreenPos c = (YScreenPos(-0.5f) + 0.25) * 2.0f;
	static_assert(c.rawValue() == -0.5f);

	SUCCEED();
}

// ----------------------------------------------------------------------------
// 2. Construction, assignment, and screen edges
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, ConstructionAndScreenEdges) {
	XScreenPos defX;
	YScreenPos defY;
	EXPECT_FLOAT_EQ(defX.rawValue(), 0.0f);
	EXPECT_FLOAT_EQ(defX.adjustedValue(), 0.0f);
	EXPECT_FLOAT_EQ(defY.rawValue(), 0.0f);
	EXPECT_FLOAT_EQ(defY.adjustedValue(), 0.0f);

	XScreenPos left(-0.5f);
	XScreenPos right(0.5);
	EXPECT_FLOAT_EQ(left.adjustedValue(), -0.5f);
	EXPECT_FLOAT_EQ(right.adjustedValue(), 0.5f);

	YScreenPos top(-0.5f);
	YScreenPos bottom(0.5);
	EXPECT_FLOAT_EQ(top.rawValue(), -0.5f);
	EXPECT_FLOAT_EQ(top.adjustedValue(), -0.5f * screenpos_detail::virtH());
	EXPECT_FLOAT_EQ(bottom.rawValue(), 0.5f);
	EXPECT_FLOAT_EQ(bottom.adjustedValue(), 0.5f * screenpos_detail::virtH());

	YScreenPos fromInt(1);
	YScreenPos fromUnsigned(2u);
	EXPECT_FLOAT_EQ(fromInt.rawValue(), 1.0f);
	EXPECT_FLOAT_EQ(fromUnsigned.rawValue(), 2.0f);
}

TEST(UnitTest_ScreenPos, AssignmentFromFloatAndDouble) {
	YScreenPos y;
	y = 0.25f;
	EXPECT_FLOAT_EQ(y.rawValue(), 0.25f);
	EXPECT_TRUE(almostEqual(y.adjustedValue(), 0.25f * screenpos_detail::virtH()));

	y = -0.5;
	EXPECT_FLOAT_EQ(y.rawValue(), -0.5f);
	EXPECT_TRUE(almostEqual(y.adjustedValue(), -0.5f * screenpos_detail::virtH()));
}

// ----------------------------------------------------------------------------
// 3. Commutativity and symmetry with float / double
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, AdditionCommutativity) {
	YScreenPos y(0.5f);
	const float expectedGL = 0.5f * screenpos_detail::virtH();

	EXPECT_TRUE(almostEqual((y + 0.0f).adjustedValue(), expectedGL));
	EXPECT_TRUE(almostEqual((0.0f + y).adjustedValue(), expectedGL));
	EXPECT_TRUE(almostEqual((y + 0.1f).adjustedValue(), 0.6f * screenpos_detail::virtH()));
	EXPECT_TRUE(almostEqual((0.1f + y).adjustedValue(), 0.6f * screenpos_detail::virtH()));
	EXPECT_TRUE(almostEqual((y + 0.1).adjustedValue(),  0.6f * screenpos_detail::virtH()));
	EXPECT_TRUE(almostEqual((0.1 + y).adjustedValue(),  0.6f * screenpos_detail::virtH()));
}

TEST(UnitTest_ScreenPos, ScalingCommutativityAndDivision) {
	YScreenPos y(0.4f);
	const float expectedDoubleGL = 0.8f * screenpos_detail::virtH();
	const float expectedHalfGL   = 0.2f * screenpos_detail::virtH();

	EXPECT_TRUE(almostEqual((y * 2.0f).adjustedValue(), expectedDoubleGL));
	EXPECT_TRUE(almostEqual((2.0f * y).adjustedValue(), expectedDoubleGL));
	EXPECT_TRUE(almostEqual((y / 2.0f).adjustedValue(), expectedHalfGL));
}

TEST(UnitTest_ScreenPos, SubtractionSymmetry) {
	YScreenPos y(0.2f);
	const float expectedGL = 0.3f * screenpos_detail::virtH();

	EXPECT_TRUE(almostEqual((-y + 0.5f).adjustedValue(), expectedGL));
	EXPECT_TRUE(almostEqual((0.5f - y).adjustedValue(),  expectedGL));
	EXPECT_TRUE(almostEqual((0.5 - y).adjustedValue(),   expectedGL));
}

// ----------------------------------------------------------------------------
// 4. std::min, std::max, and std::clamp (same-axis and explicit-hint mixed)
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, StdMinMaxAndClamp) {
	YScreenPos a(-0.2f);
	YScreenPos b(0.4f);

	// Same-axis deduction
	EXPECT_FLOAT_EQ(std::min(a, b).rawValue(), -0.2f);
	EXPECT_FLOAT_EQ(std::max(a, b).rawValue(),  0.4f);

	// Mixed-literal usage with explicit template type hint (captured by value)
	YScreenPos minRight = std::min<YScreenPos>(b, 0.25f);
	YScreenPos minLeft  = std::min<YScreenPos>(0.25f, b);
	YScreenPos maxRight = std::max<YScreenPos>(a, -0.1);
	YScreenPos maxLeft  = std::max<YScreenPos>(-0.1, a);

	EXPECT_FLOAT_EQ(minRight.rawValue(), 0.25f);
	EXPECT_FLOAT_EQ(minLeft.rawValue(),  0.25f);
	EXPECT_FLOAT_EQ(maxRight.rawValue(), -0.1f);
	EXPECT_FLOAT_EQ(maxLeft.rawValue(),  -0.1f);
	EXPECT_TRUE(almostEqual(minRight.adjustedValue(), 0.25f * screenpos_detail::virtH()));

	// std::clamp stays in screen space without double-scaling
	YScreenPos top(-0.5f);
	YScreenPos clampedTop = std::clamp<YScreenPos>(top, -0.5f, 0.5f);
	EXPECT_FLOAT_EQ(clampedTop.rawValue(), -0.5f);
	EXPECT_TRUE(almostEqual(clampedTop.adjustedValue(), -0.5f * screenpos_detail::virtH()));

	// Off-screen value 0.8f must clamp to 0.5f
	YScreenPos offscreen(0.8f);
	YScreenPos clamped = std::clamp<YScreenPos>(offscreen, -0.5f, 0.5f);
	EXPECT_FLOAT_EQ(clamped.rawValue(), 0.5f);
	EXPECT_TRUE(almostEqual(clamped.adjustedValue(), 0.5f * screenpos_detail::virtH()));
}

// ----------------------------------------------------------------------------
// 5. Explicit cross-axis raw copy (virtH applied ONLY in adjustedValue)
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, ExplicitCrossAxisCopiesRawValue) {
	XScreenPos x(0.2f);
	YScreenPos y(x);

	// Raw fraction is copied verbatim; adjustedValue applies virtH only to Y
	EXPECT_FLOAT_EQ(y.rawValue(), x.rawValue());
	EXPECT_FLOAT_EQ(x.adjustedValue(), 0.2f);
	EXPECT_TRUE(almostEqual(y.adjustedValue(), 0.2f * screenpos_detail::virtH()));

	XScreenPos backToX(y);
	EXPECT_FLOAT_EQ(backToX.rawValue(), x.rawValue());
	EXPECT_FLOAT_EQ(backToX.adjustedValue(), x.adjustedValue());
}
TEST(UnitTest_ScreenPos, VisualAspectRatioUsesAdjustedValuesExplicitly) {
	// Full screen (1.0 x 1.0 raw) has visual AR = 1 / virtH (16:9)
	XScreenPos fullW(1.0f);
	YScreenPos fullH(1.0f);
	EXPECT_TRUE(almostEqual(fullW.adjustedValue() / fullH.adjustedValue(), 1.0f / screenpos_detail::virtH()));

	// 4:1 texture sized via explicit rawAR = texAR * virtH yields exact 4:1 GL quad
	const float texAR = 400.0f / 100.0f;
	XScreenPos quadW(0.3f);
	YScreenPos quadH(quadW.rawValue() / (texAR * screenpos_detail::virtH()));
	EXPECT_TRUE(almostEqual(quadW.adjustedValue() / quadH.adjustedValue(), texAR));
}


// ----------------------------------------------------------------------------
// 6. Same-axis and cross-axis division (dimensionless visual ratios)
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, SameAxisDivisionReturnsDimensionlessRatio) {
	YScreenPos a(0.4f);
	YScreenPos b(0.2f);
	EXPECT_TRUE(almostEqual(a / b, 2.0f));

	YScreenPos minY(0.0f);
	YScreenPos maxY(0.4f);
	YScreenPos midY(0.2f);
	EXPECT_TRUE(almostEqual((midY - minY) / (maxY - minY), 0.5f));

	XScreenPos minX(-0.5f);
	XScreenPos maxX(0.5f);
	XScreenPos qX(-0.25f);
	EXPECT_TRUE(almostEqual((qX - minX) / (maxX - minX), 0.25f));
}

// ----------------------------------------------------------------------------
// 7. Comparisons and epsilon boundary
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, ComparisonsAndEpsilonBoundary) {
	YScreenPos a(0.5f);
	YScreenPos b(0.5f);
	YScreenPos c(0.25f);

	EXPECT_TRUE(a == b);
	EXPECT_FALSE(a != b);
	EXPECT_TRUE(c < a);
	EXPECT_TRUE(a > c);
	EXPECT_TRUE(a <= b);
	EXPECT_TRUE(a >= b);
	EXPECT_TRUE(c <= a);
	EXPECT_TRUE(a >= c);

	// Symmetric comparisons with float and double literals
	EXPECT_TRUE(a == 0.5f);
	EXPECT_TRUE(0.5f == a);
	EXPECT_TRUE(a == 0.5);
	EXPECT_TRUE(0.5 == a);
	EXPECT_TRUE(a > 0.0f);
	EXPECT_TRUE(0.0f < a);
	EXPECT_TRUE(a >= 0.5);
	EXPECT_TRUE(0.5 <= a);

	// 1-ULP neighbor must compare equal and be neither < nor >
	YScreenPos oneUlpAbove(std::nextafter(0.5f, 1.0f));
	EXPECT_TRUE(a == oneUlpAbove);
	EXPECT_FALSE(a < oneUlpAbove);
	EXPECT_FALSE(a > oneUlpAbove);
	EXPECT_TRUE(a <= oneUlpAbove);
	EXPECT_TRUE(a >= oneUlpAbove);
}

// ----------------------------------------------------------------------------
// 8. Compound assignments and unary operators
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, CompoundAssignmentsAndUnary) {
	YScreenPos y(-0.5f);
	y += 0.25f;
	EXPECT_TRUE(almostEqual(y.rawValue(), -0.25f));

	y += 0.25;
	EXPECT_TRUE(almostEqual(y.rawValue(), 0.0f));

	y += YScreenPos(0.2f);
	EXPECT_TRUE(almostEqual(y.rawValue(), 0.2f));

	y -= 0.1f;
	EXPECT_TRUE(almostEqual(y.rawValue(), 0.1f));

	y *= 4.0f;
	EXPECT_TRUE(almostEqual(y.rawValue(), 0.4f));

	y /= 2.0f;
	EXPECT_TRUE(almostEqual(y.rawValue(), 0.2f));

	EXPECT_TRUE(almostEqual((+y).rawValue(), 0.2f));
	EXPECT_TRUE(almostEqual((-y).rawValue(), -0.2f));
	EXPECT_TRUE(almostEqual((-y).adjustedValue(), -0.2f * screenpos_detail::virtH()));
}

// ----------------------------------------------------------------------------
// 9. Math helpers & mixed float/double animation expressions
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, HelpersAndMixedAnimationArithmetic) {
	YScreenPos edge(-0.5f);
	YScreenPos mag = abs(edge);
	EXPECT_TRUE(almostEqual(mag.rawValue(), 0.5f));
	EXPECT_TRUE(almostEqual(mag.adjustedValue(), 0.5f * screenpos_detail::virtH()));

	YScreenPos mid = lerp(YScreenPos(-0.5f), YScreenPos(0.5f), 0.25);
	EXPECT_TRUE(almostEqual(mid.rawValue(), -0.25f));
	EXPECT_TRUE(almostEqual(mid.adjustedValue(), -0.25f * screenpos_detail::virtH()));

	double animT = 0.5;
	float margin = 0.05f;
	YScreenPos animated = edge + margin + 0.4 * animT;
	EXPECT_TRUE(almostEqual(animated.rawValue(), -0.25f));
	EXPECT_TRUE(almostEqual(animated.adjustedValue(), -0.25f * screenpos_detail::virtH()));
}

TEST(UnitTest_ScreenPos, NaNAndInfHelpersAndComparisons) {
	YScreenPos finiteVal(0.25f);
	YScreenPos nanVal(std::numeric_limits<float>::quiet_NaN());
	YScreenPos infVal(std::numeric_limits<float>::infinity());

	// Direct ADL calls
	EXPECT_FALSE(isnan(finiteVal));
	EXPECT_FALSE(isinf(finiteVal));
	EXPECT_TRUE(isfinite(finiteVal));

	EXPECT_TRUE(isnan(nanVal));
	EXPECT_FALSE(isinf(nanVal));
	EXPECT_FALSE(isfinite(nanVal));

	EXPECT_FALSE(isnan(infVal));
	EXPECT_TRUE(isinf(infVal));
	EXPECT_FALSE(isfinite(infVal));

	// Generic template ADL compatibility (`using std::isnan;`)
	EXPECT_TRUE(test_traits::genericIsNaN(nanVal));
	EXPECT_FALSE(test_traits::genericIsNaN(finiteVal));
	EXPECT_TRUE(test_traits::genericIsFinite(finiteVal));
	EXPECT_FALSE(test_traits::genericIsFinite(infVal));

	// IEEE-754 NaN comparison semantics
	EXPECT_FALSE(nanVal == nanVal);
	EXPECT_TRUE(nanVal != nanVal);
	EXPECT_FALSE(nanVal == finiteVal);
	EXPECT_TRUE(nanVal != finiteVal);
	EXPECT_FALSE(nanVal < finiteVal);
	EXPECT_FALSE(nanVal > finiteVal);
	EXPECT_FALSE(nanVal <= finiteVal);
	EXPECT_FALSE(nanVal >= finiteVal);
}
// ----------------------------------------------------------------------------
// 10. fmt::formatter output
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, FmtFormatterOutput) {
	XScreenPos x(0.5f);
	YScreenPos y(0.5f);

	EXPECT_EQ(fmt::format("{}", x), "0.50000(raw: 0.50000)");
	EXPECT_EQ(fmt::format("{}", y), "0.28125(raw: 0.50000)");
}

// ----------------------------------------------------------------------------
// 11. Trigonometric friend helpers (sin / cos on raw m_value)
// ----------------------------------------------------------------------------
TEST(UnitTest_ScreenPos, SinAndCosReturnDoubleOnRawValue) {
	static_assert(std::is_same_v<decltype(sin(std::declval<XScreenPos>())), double>);
	static_assert(std::is_same_v<decltype(sin(std::declval<YScreenPos>())), double>);
	static_assert(std::is_same_v<decltype(cos(std::declval<XScreenPos>())), double>);
	static_assert(std::is_same_v<decltype(cos(std::declval<YScreenPos>())), double>);

	constexpr float kPi     = 3.14159265358979323846f;
	constexpr float kHalfPi = kPi * 0.5f;

	// Cardinal angles
	EXPECT_TRUE(almostEqual(sin(XScreenPos(0.0f)),     0.0));
	EXPECT_TRUE(almostEqual(cos(XScreenPos(0.0f)),     1.0));
	EXPECT_TRUE(almostEqual(sin(YScreenPos(kHalfPi)),   1.0, 1e-6));
	EXPECT_TRUE(almostEqual(cos(YScreenPos(kHalfPi)),   0.0, 1e-6));
	EXPECT_TRUE(almostEqual(sin(YScreenPos(kPi)),       0.0, 1e-6));
	EXPECT_TRUE(almostEqual(cos(YScreenPos(kPi)),      -1.0, 1e-6));
	EXPECT_TRUE(almostEqual(sin(XScreenPos(-kHalfPi)), -1.0, 1e-6));
	EXPECT_TRUE(almostEqual(cos(XScreenPos(-kHalfPi)),  0.0, 1e-6));
	// Operates strictly on raw m_value (Window::virtH() must not distort YScreenPos)
	XScreenPos xOne(1.0f);
	YScreenPos yOne(1.0f);
	EXPECT_DOUBLE_EQ(sin(yOne), sin(xOne));
	EXPECT_DOUBLE_EQ(cos(yOne), cos(xOne));
	EXPECT_TRUE(almostEqual(sin(yOne), std::sin(1.0)));
	EXPECT_TRUE(almostEqual(cos(yOne), std::cos(1.0)));
}

TEST(ScreenPosTest, SinAndCosIdentitiesGenericAdlAndSpecialValues) {
	YScreenPos y(0.75f);
	const double s = sin(y);
	const double c = cos(y);

	// Pythagorean identity & odd/even symmetry
	EXPECT_TRUE(almostEqual(s * s + c * c, 1.0));
	EXPECT_TRUE(almostEqual(sin(-y), -s));
	EXPECT_TRUE(almostEqual(cos(-y),  c));

	// Generic template ADL compatibility (`using std::sin;` / `using std::cos;`)
	static_assert(std::is_same_v<decltype(test_traits::genericSin(y)), double>);
	static_assert(std::is_same_v<decltype(test_traits::genericCos(y)), double>);
	EXPECT_DOUBLE_EQ(test_traits::genericSin(y), s);
	EXPECT_DOUBLE_EQ(test_traits::genericCos(y), c);

	// NaN and Inf propagate to NaN
	YScreenPos nanVal(std::numeric_limits<float>::quiet_NaN());
	YScreenPos infVal(std::numeric_limits<float>::infinity());
	EXPECT_TRUE(std::isnan(sin(nanVal)));
	EXPECT_TRUE(std::isnan(cos(nanVal)));
	EXPECT_TRUE(std::isnan(sin(infVal)));
	EXPECT_TRUE(std::isnan(cos(infVal)));
}
