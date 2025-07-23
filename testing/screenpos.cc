#include "common.hh"

#include "screenpos.hh"

TEST(ScreenPosTest, ConstructorVerification) {
    // Default constructor
    XScreenPos x_default;
    YScreenPos y_default;
    EXPECT_FLOAT_EQ(x_default.rawValue(), 0.0f);
    EXPECT_FLOAT_EQ(y_default.rawValue(), 0.0f);

    // Value constructors
    XScreenPos x_float(10.5f);
    YScreenPos y_double(20.25);
    EXPECT_FLOAT_EQ(x_float.rawValue(), 10.5f);
    EXPECT_FLOAT_EQ(y_double.rawValue(), 20.25f);

    // Explicit integer constructors
    XScreenPos x_int(50);
    YScreenPos y_uint(100u);
    EXPECT_FLOAT_EQ(x_int.rawValue(), 50.0f);
    EXPECT_FLOAT_EQ(y_uint.rawValue(), 100.0f);
    
    // Copy constructor
    XScreenPos x_copy(x_float);
    YScreenPos y_copy(y_double);
    EXPECT_FLOAT_EQ(x_copy.rawValue(), 10.5f);
    EXPECT_FLOAT_EQ(y_copy.rawValue(), 20.25f);
}

TEST(ScreenPosTest, ValueAccessAndConversion) {
    XScreenPos x(100.0f);
    YScreenPos y(2.0f);

    // rawValue() should return the internal value directly.
    EXPECT_FLOAT_EQ(x.rawValue(), 100.0f);
    EXPECT_FLOAT_EQ(y.rawValue(), 2.0f);
    
    // adjustedValue() should scale for VERTICAL axis only.
    EXPECT_FLOAT_EQ(x.adjustedValue(), x.rawValue()); // Horizontal is unchanged.
    EXPECT_FLOAT_EQ(y.adjustedValue(), y.rawValue() * Window::virtH()); // Vertical is scaled.

    // operator float() should return the adjustedValue.
    float x_float = x;
    float y_float = y;
    EXPECT_FLOAT_EQ(x_float, x.adjustedValue());
    EXPECT_FLOAT_EQ(y_float, y.adjustedValue());
    
    // operator double() should return the rawValue.
    double x_double = x;
    double y_double = y;
    EXPECT_DOUBLE_EQ(x_double, static_cast<double>(x.rawValue()));
    EXPECT_DOUBLE_EQ(y_double, static_cast<double>(y.rawValue()));
}

TEST(ScreenPosTest, ComparisonOperators) {
    XScreenPos x1(10.f), x2(20.f), x3(10.000001f);
    float f1 = 10.f, f2 = 20.f;

    // Comparisons between two ScreenPos objects
    EXPECT_TRUE(x1 == x3); // Test near-equality
    EXPECT_TRUE(x1 != x2);
    EXPECT_TRUE(x1 < x2);
    EXPECT_TRUE(x2 > x1);
    EXPECT_TRUE(x1 <= x2);
    EXPECT_TRUE(x1 <= x3);
    EXPECT_TRUE(x2 >= x1);
    EXPECT_TRUE(x3 >= x1);

    // Comparisons between a ScreenPos object and a float
    EXPECT_TRUE(x1 == f1);
    EXPECT_TRUE(x1 != f2);
    EXPECT_TRUE(x1 < f2);
    EXPECT_TRUE(x2 > f1);
    EXPECT_TRUE(x1 <= f2);
    EXPECT_TRUE(x2 >= f1);

    // Comparisons between a float and a ScreenPos object
    EXPECT_TRUE(f1 == x1);
    EXPECT_TRUE(f2 != x1);
    EXPECT_TRUE(f1 < x2);
    EXPECT_TRUE(f2 > x1);
    EXPECT_TRUE(f1 <= x2);
    EXPECT_TRUE(f2 >= x1);
}

TEST(ScreenPosTest, AssignmentOperators) {
    XScreenPos x1(10.f), x2;
    YScreenPos y1(20.f);

    x2 = x1;
    EXPECT_FLOAT_EQ(x2.rawValue(), x1.rawValue());

    x2 = 50.5f;
    EXPECT_FLOAT_EQ(x2.rawValue(), 50.5f);
}

TEST(ScreenPosTest, CompoundAssignmentOperators) {
    XScreenPos x(10.f);
    x += 5.f;
    EXPECT_FLOAT_EQ(x.rawValue(), 15.f);

    x -= 10.f;
    EXPECT_FLOAT_EQ(x.rawValue(), 5.f);

    x *= 3.f;
    EXPECT_FLOAT_EQ(x.rawValue(), 15.f);

    x /= 5.f;
    EXPECT_FLOAT_EQ(x.rawValue(), 3.f);
}

TEST(ScreenPosTest, ArithmeticOperators) {
    XScreenPos x(20.f);
    YScreenPos y(4.f);
    
    // Unary minus
    XScreenPos neg_x = -x;
    EXPECT_FLOAT_EQ(neg_x.rawValue(), -20.f);
    
    // Arithmetic with floats
    EXPECT_FLOAT_EQ((x + 10.f).rawValue(), 30.f);
    EXPECT_FLOAT_EQ((x - 10.f).rawValue(), 10.f);
    EXPECT_FLOAT_EQ((x * 2.f).rawValue(), 40.f);
    EXPECT_FLOAT_EQ((x / 2.f).rawValue(), 10.f);

    // Verify original values are not modified.
    EXPECT_FLOAT_EQ(x.rawValue(), 20.f);
    EXPECT_FLOAT_EQ(y.rawValue(), 4.f);
}

TEST(ScreenPosTest, FreeFunctionArithmetic) {
    XScreenPos x(10.f);

    // Test free functions with float as the left-hand side.
    EXPECT_FLOAT_EQ(5.f + x, 15.f);
    EXPECT_FLOAT_EQ(12.f - x, 2.f);
    EXPECT_FLOAT_EQ(3.f * x, 30.f);
    EXPECT_FLOAT_EQ(50.f / x, 5.f);
    
    // Test free functions with double as the left-hand side.
    EXPECT_DOUBLE_EQ(5.0 + x, 15.0);
    EXPECT_DOUBLE_EQ(12.0 - x, 2.0);
    EXPECT_DOUBLE_EQ(3.0 * x, 30.0);
    EXPECT_DOUBLE_EQ(50.0 / x, 5.0);
}