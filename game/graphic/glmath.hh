#pragma once

#include "../screenpos.hh"

#define GLM_ENABLE_EXPERIMENTAL
#include <epoxy/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_access.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_operation.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <type_traits>
#include <utility>
#include <fmt/format.h>

namespace glmath {

	using dvec4 = glm::highp_dvec4;
	using mat3 = glm::highp_mat3;
	using mat4 = glm::highp_mat4;

	namespace detail {

		template <typename T>
		inline constexpr bool is_scalar_v =
			std::is_arithmetic_v<T> && !std::is_same_v<std::remove_cv_t<T>, bool>;

		template <typename T>
		struct is_screen_pos : std::false_type {};
		template <CoordAxis Axis>
		struct is_screen_pos<ScreenPos<Axis>> : std::true_type {};
		template <typename T>
		inline constexpr bool is_screen_pos_v = is_screen_pos<std::decay_t<T>>::value;

		template <std::size_t N> struct glm_vec_type;
		template <> struct glm_vec_type<2> { using type = glm::vec2; };
		template <> struct glm_vec_type<3> { using type = glm::vec3; };
		template <> struct glm_vec_type<4> { using type = glm::vec4; };
		template <std::size_t N> using glm_vec_t = typename glm_vec_type<N>::type;

		template <typename T, typename = void>
		struct vec_traits {
			static constexpr bool valid = false;
			static constexpr std::size_t count = 0;
		};

		template <typename T>
		struct vec_traits<T, std::enable_if_t<is_scalar_v<T>>> {
			static constexpr bool valid = true;
			static constexpr std::size_t count = 1;
		};

		template <CoordAxis Axis>
		struct vec_traits<ScreenPos<Axis>> {
			static constexpr bool valid = true;
			static constexpr std::size_t count = 1;
		};

		template <glm::length_t L, typename T, glm::qualifier Q>
		struct vec_traits<glm::vec<L, T, Q>> {
			static constexpr bool valid = true;
			static constexpr std::size_t count = static_cast<std::size_t>(L);
		};

		template <typename... Args>
		inline constexpr std::size_t total_components_v =
			(std::size_t{0} + ... + vec_traits<std::decay_t<Args>>::count);

		// Enforces XScreenPos in X/W-like slots (0, and 2 for vec4 rects)
		// and YScreenPos in Y/H-like slots (1, and 3 for vec4 rects).
		template <std::size_t N, std::size_t Idx, typename T>
		constexpr bool slot_allowed() {
			using U = std::decay_t<T>;
			if constexpr (is_screen_pos_v<U>) {
				if constexpr (Idx == 0) {
					return std::is_same_v<U, XScreenPos>;
				} else if constexpr (Idx == 1) {
					return std::is_same_v<U, YScreenPos>;
				} else if constexpr (N == 4 && Idx == 2) {
					return std::is_same_v<U, XScreenPos>;
				} else if constexpr (N == 4 && Idx == 3) {
					return std::is_same_v<U, YScreenPos>;
				} else {
					return false;
				}
			} else {
				return vec_traits<U>::valid;
			}
		}

		template <std::size_t N, std::size_t Idx>
		constexpr bool all_slots_allowed() {
			return true;
		}

		template <std::size_t N, std::size_t Idx, typename First, typename... Rest>
		constexpr bool all_slots_allowed() {
			return slot_allowed<N, Idx, First>() &&
			       all_slots_allowed<N, Idx + vec_traits<std::decay_t<First>>::count, Rest...>();
		}

		template <CoordAxis Axis>
		inline float toGL(ScreenPos<Axis> p) {
			return p.adjustedValue();
		}

		template <typename T, std::enable_if_t<is_scalar_v<T>, int> = 0>
		constexpr float toGL(T v) {
			return static_cast<float>(v);
		}

		template <std::size_t N, std::size_t Idx>
		constexpr void write_components(float (&)[N]) {}

		template <std::size_t N, std::size_t Idx, typename First, typename... Rest>
		constexpr void write_components(float (&out)[N], First const& first, Rest const&... rest) {
			using U = std::decay_t<First>;
			if constexpr (is_scalar_v<U> || is_screen_pos_v<U>) {
				out[Idx] = toGL(first);
				write_components<N, Idx + 1>(out, rest...);
			} else {
				constexpr std::size_t L = vec_traits<U>::count;
				for (std::size_t i = 0; i < L; ++i) {
					out[Idx + i] = static_cast<float>(first[static_cast<glm::length_t>(i)]);
				}
				write_components<N, Idx + L>(out, rest...);
			}
		}

		// 0 args -> zero-initialized vector
		template <std::size_t N>
		constexpr glm_vec_t<N> make_vec() {
			return glm_vec_t<N>(0.0f);
		}

		// 1 arg: scalar splat
		template <std::size_t N, typename S, std::enable_if_t<is_scalar_v<S>, int> = 0>
		constexpr glm_vec_t<N> make_vec(S s) {
			return glm_vec_t<N>(toGL(s));
		}

		// 1 arg: vector copy / type conversion / truncation (L >= N)
		template <std::size_t N, glm::length_t L, typename T, glm::qualifier Q,
			std::enable_if_t<(static_cast<std::size_t>(L) >= N), int> = 0>
		constexpr glm_vec_t<N> make_vec(glm::vec<L, T, Q> const& v) {
			if constexpr (N == 2) {
				return glm::vec2(static_cast<float>(v[0]), static_cast<float>(v[1]));
			} else if constexpr (N == 3) {
				return glm::vec3(static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]));
			} else {
				return glm::vec4(static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]), static_cast<float>(v[3]));
			}
		}

		// 2+ args: any mix of scalars, smaller glm::vecs, and axis-checked ScreenPos summing to N
		template <std::size_t N, typename... Args,
			std::enable_if_t<(sizeof...(Args) >= 2) &&
			                 (total_components_v<Args...> == N) &&
			                 all_slots_allowed<N, 0, Args...>(), int> = 0>
		constexpr glm_vec_t<N> make_vec(Args const&... args) {
			float out[N]{};
			write_components<N, 0>(out, args...);
			if constexpr (N == 2) {
				return glm::vec2(out[0], out[1]);
			} else if constexpr (N == 3) {
				return glm::vec3(out[0], out[1], out[2]);
			} else {
				return glm::vec4(out[0], out[1], out[2], out[3]);
			}
		}

	} // namespace detail

	template <typename... Args,
		typename = decltype(detail::make_vec<2>(std::declval<Args const&>()...))>
	constexpr glm::vec2 vec2(Args const&... args) {
		return detail::make_vec<2>(args...);
	}

	template <typename... Args,
		typename = decltype(detail::make_vec<3>(std::declval<Args const&>()...))>
	constexpr glm::vec3 vec3(Args const&... args) {
		return detail::make_vec<3>(args...);
	}

	template <typename... Args,
		typename = decltype(detail::make_vec<4>(std::declval<Args const&>()...))>
	constexpr glm::vec4 vec4(Args const&... args) {
		return detail::make_vec<4>(args...);
	}

	// Non-float scalar multiplication (e.g., double in mix()) without colliding with glm::operator*(float, vecN)
	template <typename Scalar,
		std::enable_if_t<detail::is_scalar_v<Scalar> && !std::is_same_v<Scalar, float>, int> = 0>
	inline glm::vec2 operator*(Scalar k, glm::vec2 const& v) {
		return glm::vec2(static_cast<float>(k * v.x), static_cast<float>(k * v.y));
	}

	template <typename Scalar,
		std::enable_if_t<detail::is_scalar_v<Scalar> && !std::is_same_v<Scalar, float>, int> = 0>
	inline glm::vec3 operator*(Scalar k, glm::vec3 const& v) {
		return glm::vec3(static_cast<float>(k * v.x), static_cast<float>(k * v.y), static_cast<float>(k * v.z));
	}

	template <typename Scalar,
		std::enable_if_t<detail::is_scalar_v<Scalar> && !std::is_same_v<Scalar, float>, int> = 0>
	inline glm::vec4 operator*(Scalar k, glm::vec4 const& v) {
		return glm::vec4(static_cast<float>(k * v.x), static_cast<float>(k * v.y), static_cast<float>(k * v.z), static_cast<float>(k * v.w));
	}

	template <typename T>
	T mix(T const& a, T const& b, double blend) {
		return (1.0 - blend) * a + blend * b;
	}

	inline mat4 translate(glm::vec3 const& v) { return glm::translate(mat4(1.0f), v); }
	inline mat4 scale(glm::vec3 const& v) { return glm::scale(mat4(1.0f), v); }
	inline mat4 scale(float k) { return glm::scale(mat4(1.0f), glm::vec3(k)); }
	inline mat4 diagonal(glm::vec4 const& v) { return glm::diagonal4x4(v); }
	inline mat4 rotate(float rad, glm::vec3 axis) { return glm::rotate(mat4(1.0f), rad, glm::normalize(axis)); }

} // namespace glmath

template <>
struct fmt::formatter<glm::vec3> : fmt::formatter<std::string> {
	auto format(glm::vec3 v, format_context &ctx) const -> decltype(ctx.out()) {
		return format_to(ctx.out(),
			"x={:.5f}, y={:.5f}, z={:.5f}", v.x, v.y, v.z
		);
	}
};