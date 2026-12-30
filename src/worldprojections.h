// SPDX-License-Identifier: MIT
#pragma once

#include "projection.h"

inline namespace coordinates
{
	namespace cartography
	{
		/// Spherical world maps. Work in radians and units of the WGS84 semi-major axis.
		/// Methods with horizontal parallels admit inversion by monotone northing.
		enum class WorldMethod
		{
			sinusoidal,
			mollweide,
			equalEarth,
			robinson,
			winkelTripel
		};

		template<WorldMethod Method>
		class World : public Plane<World<Method>>
		{
			using Base = Plane<World>;
			friend Base;

		public:
			explicit World(degrees<> centralMeridian = degrees<>(0))
			    : Base(degrees<>(0), centralMeridian)
			{
			}

		private:
			// Robinson's tabulated parallel lengths and distances at five degree intervals.
			// Cubic Hermite interpolation with one-sided slopes at the poles.
			static double interpolate(const std::array<double, 19>& a, double u)
			{
				const auto   i = std::min(static_cast<std::size_t>(u), std::size_t{17});
				const double t = u - static_cast<double>(i);
				const double v = a[i], w = a[i + 1];
				const double left  = i == 0 ? 0.0 : (w - a[i - 1]) / 2;
				const double right = i == 17 ? (3 * w - 4 * v + a[i - 1]) / 2 : (a[i + 2] - v) / 2;
				const double slope = i == 0 && v == 0 ? w : left;
				return v + t * (slope + t * (3 * (w - v) - 2 * slope - right + t * (slope + right - 2 * (w - v))));
			}

			static Offset unit(double p, double l)
			{
				if constexpr (Method == WorldMethod::sinusoidal)
					return {l * std::cos(p), p};
				if constexpr (Method == WorldMethod::mollweide)
				{
					// Solve 2 theta + sin(2 theta) = pi sin(phi) on a closed interval.
					double       lo = 0, hi = pi / 2;
					const double target = pi * std::abs(std::sin(p));
					for (int i = 0; i < 52; ++i)
					{
						const double mid = (lo + hi) / 2;
						if (2 * mid + std::sin(2 * mid) < target)
							lo = mid;
						else
							hi = mid;
					}
					const double theta = std::copysign(target == pi ? pi / 2 : (target == 0 ? 0 : (lo + hi) / 2), p);
					return {2 * std::numbers::sqrt2 * l * std::cos(theta) / pi, std::numbers::sqrt2 * std::sin(theta)};
				}
				if constexpr (Method == WorldMethod::equalEarth)
				{
					constexpr double a = 1.340264, b = -0.081106, a3 = 0.000893, d = 0.003796, m = std::numbers::sqrt3 / 2;
					const double     theta = std::asin(m * std::sin(p)), t = theta * theta, s = t * t * t;
					return {l * std::cos(theta) / (m * (a + 3 * b * t + s * (7 * a3 + 9 * d * t))), theta * (a + b * t + s * (a3 + d * t))};
				}
				if constexpr (Method == WorldMethod::robinson)
				{
					static constexpr std::array<double, 19>
					        x{1, .9986, .9954, .99, .9822, .973, .96, .9427, .9216, .8962, .8679, .835, .7986, .7597, .7186, .6732, .6213, .5722, .5322};
					static constexpr std::array<double, 19>
					             y{0, .062, .124, .186, .248, .31, .372, .434, .4958, .5571, .6176, .6769, .7346, .7903, .8435, .8936, .9394, .9761, 1};
					const double u = std::abs(p) / (5 * rad);
					return {.8487 * l * interpolate(x, u), std::copysign(1.3523 * interpolate(y, u), p)};
				}
				const double alpha = std::acos(std::clamp(std::cos(p) * std::cos(l / 2), -1., 1.));
				const double k     = alpha == 0 ? 1. : alpha / std::sin(alpha);
				return {l / pi + k * std::cos(p) * std::sin(l / 2), (p + k * std::sin(p)) / 2};
			}

			Offset forward(double p, double l) const
			{
				auto [x, y] = unit(p, l);
				return {radius * x, radius * y};
			}
			Angles inverse(double east, double north) const
			{
				const double x = east / radius, y = north / radius;
				if constexpr (Method == WorldMethod::winkelTripel)
				{
					// Coupled inverse. Only return a result if the forward residual agrees.
					double           p = std::clamp(y, -pi / 2, pi / 2), l = std::clamp(x, -pi, pi);
					constexpr double h = 1e-6;
					for (int i = 0; i < 24; ++i)
					{
						auto [u, v] = unit(p, l);
						if (std::hypot(u - x, v - y) < 1e-13)
							return {p, l};
						auto         a = unit(p + h, l), b = unit(p, l + h);
						const double det = (a.east - u) * (b.north - v) - (b.east - u) * (a.north - v);
						if (std::abs(det) < 1e-20)
							break;
						p = std::clamp(p + h * ((x - u) * (b.north - v) - (y - v) * (b.east - u)) / det, -pi / 2, pi / 2);
						l = std::clamp(l + h * ((y - v) * (a.east - u) - (x - u) * (a.north - v)) / det, -pi, pi);
					}
					throw std::domain_error("Outside Winkel Tripel map");
				}
				if constexpr (Method == WorldMethod::mollweide)
				{
					if (!(std::abs(y) < std::numbers::sqrt2))
						throw std::domain_error("Outside map or indeterminate pole");
					const double theta = std::asin(y / std::numbers::sqrt2);
					return {std::asin(std::clamp((2 * theta + std::sin(2 * theta)) / pi, -1., 1.)), pi * x / (2 * std::numbers::sqrt2 * std::cos(theta))};
				}
				if (std::abs(y) > unit(pi / 2, 0).north + 1e-14)
					throw std::domain_error("Outside world map");
				double lo = -pi / 2, hi = pi / 2;
				for (int i = 0; i < 55; ++i)
				{
					const double p = (lo + hi) / 2;
					if (unit(p, 0).north < y)
						lo = p;
					else
						hi = p;
				}
				const double p     = (lo + hi) / 2;
				const double width = unit(p, 1).east;
				if (width < 1e-12)
					throw std::domain_error("Longitude undefined at pole");
				return {p, x / width};
			}
		};
	}    // namespace cartography
	using Sinusoidal   = cartography::World<cartography::WorldMethod::sinusoidal>;
	using Mollweide    = cartography::World<cartography::WorldMethod::mollweide>;
	using EqualEarth   = cartography::World<cartography::WorldMethod::equalEarth>;
	using Robinson     = cartography::World<cartography::WorldMethod::robinson>;
	using WinkelTripel = cartography::World<cartography::WorldMethod::winkelTripel>;
}    // namespace coordinates
