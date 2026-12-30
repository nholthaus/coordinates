// SPDX-License-Identifier: MIT
#pragma once

#include "algorithm.h"
#include "datum.h"
#include "mapprojection.h"
#include "positionGeodetic.h"

inline namespace coordinates
{
	/// Ellipsoidal distance and bearing from the origin. Restrict the antipodal cap
	/// where the underlying Vincenty implementation can fall back to spherical distance.
	template<class Datum = WGS84_G1674>
	class AzimuthalEquidistant : public cartography::Plane<AzimuthalEquidistant<Datum>, Datum>
	{
		using Base = cartography::Plane<AzimuthalEquidistant<Datum>, Datum>;
		friend Base;

	public:
		static constexpr bool wraps = false;
		AzimuthalEquidistant(degrees<> lat, degrees<> lon)
		    : Base(lat, lon)
		    , m_center(lat, lon, meters<>(0))
		{
		}
		explicit AzimuthalEquidistant(const PositionGeodetic<Datum>& center)
		    : AzimuthalEquidistant(center.latitude().template to<degrees<>>(), center.longitude().template to<degrees<>>())
		{
		}

	private:
		PositionGeodetic<Datum> m_center;
		bool                    contains(double phi, double lambda) const
		{
			return std::sin(this->origin) * std::sin(phi) + std::cos(this->origin) * std::cos(phi) * std::cos(lambda) > -0.9998476951563913;
		}
		cartography::Offset forward(double phi, double lambda) const
		{
			const auto   result = m_center.inverseTo(PositionGeodetic<Datum>(degrees<>(phi / cartography::rad),
                                                                           degrees<>(cartography::wrap(lambda + this->meridian) / cartography::rad),
                                                                           meters<>(0)));
			const double r      = result.distance().template to<meters<>>().value();
			const double az     = result.initialBearing().template to<radians<>>().value();
			return {r * std::sin(az), r * std::cos(az)};
		}
		cartography::Angles inverse(double x, double y) const
		{
			const auto distance = std::hypot(x, y);
			if (distance > cartography::pi * cartography::radius)
				throw std::domain_error("Outside geodesic disk");
			if (distance == 0)
				return {this->origin, 0};
			const auto  destination = m_center.destination(degrees<>(std::atan2(x, y) / cartography::rad), meters<>(distance));
			const auto& p           = destination.destination();
			return {p.latitude().template to<radians<>>().value(), cartography::wrap(p.longitude().template to<radians<>>().value() - this->meridian)};
		}
	};

	namespace cartography
	{
		inline double isometric(double phi)
		{
			return std::asinh(std::tan(phi)) - eccentricity * std::atanh(eccentricity * std::sin(phi));
		}

		/// Fourth-order Krueger series for regional WGS84 grids. Restrict the domain
		/// to 15 degrees from the central meridian to bound series truncation.
		template<bool Zoned>
		class Transverse : public Plane<Transverse<Zoned>>
		{
			using Base = Plane<Transverse<Zoned>>;
			friend Base;

		public:
			static constexpr bool wraps = false;
			explicit Transverse(degrees<> lon, degrees<> lat = degrees<>(0))
			    requires(!Zoned)
			    : Base(lat, lon)
			    , m_origin(series(this->origin, 0).north)
			{
			}
			Transverse(int zone, Hemisphere hemisphere)
			    requires Zoned
			    : Base(degrees<>(0), degrees<>(6.0 * zone - 183.0), hemisphere == Hemisphere::South ? 1.0 : 0.0)
			    , m_origin(0)
			{
				if (zone < 1 || zone > 60)
					throw std::invalid_argument("UTM zone must be 1 through 60");
			}

		private:
			double                      m_origin;
			static constexpr double     n = 1 / (2 * 298.257223563 - 1), n2 = n * n, n3 = n2 * n, n4 = n3 * n;
			static constexpr double     scale = radius / (1 + n) * (1 + n2 / 4 + n4 / 64) * (Zoned ? 0.9996 : 1);
			static constexpr std::array alpha{n / 2 - 2 * n2 / 3 + 5 * n3 / 16 + 41 * n4 / 180,
			                                  13 * n2 / 48 - 3 * n3 / 5 + 557 * n4 / 1440,
			                                  61 * n3 / 240 - 103 * n4 / 140,
			                                  49561 * n4 / 161280};
			bool                        contains(double phi, double lambda) const
			{
				if (std::abs(lambda) > 15 * rad + 1e-14)
					return false;
				if constexpr (Zoned)
					return this->first ? phi >= -80 * rad - 1e-14 && phi <= 1e-14 : phi >= -1e-14 && phi <= 84 * rad + 1e-14;
				return true;
			}
			static Offset correction(double eta, double xi)
			{
				Offset delta{};
				for (std::size_t j = 0; j < alpha.size(); ++j)
				{
					const double h = 2.0 * static_cast<double>(j + 1);
					delta.east += alpha[j] * std::cos(h * xi) * std::sinh(h * eta);
					delta.north += alpha[j] * std::sin(h * xi) * std::cosh(h * eta);
				}
				return delta;
			}
			static Offset series(double phi, double lambda)
			{
				const double tau   = std::sinh(isometric(phi));
				const double xi    = std::atan2(tau, std::cos(lambda));
				const double eta   = std::asinh(std::sin(lambda) / std::hypot(tau, std::cos(lambda)));
				const auto   delta = correction(eta, xi);
				return {eta + delta.east, xi + delta.north};
			}
			Offset forward(double phi, double lambda) const
			{
				const auto r = series(phi, lambda);
				return {scale * r.east + (Zoned ? 500000.0 : 0.0), scale * (r.north - m_origin) + this->first * 10000000};
			}
			Angles inverse(double x, double y) const
			{
				const double u = (x - (Zoned ? 500000.0 : 0.0)) / scale, v = (y - this->first * 10000000) / scale + m_origin;
				if (std::abs(u) > 0.3 || std::abs(v) > pi / 2 + 1e-12)
					throw std::domain_error("Outside transverse grid");
				double eta = u, xi = v;
				for (int j = 0; j < 9; ++j)
				{
					const auto delta = correction(eta, xi);
					eta              = u - delta.east;
					xi               = v - delta.north;
				}
				const double psi = std::asinh(std::sin(xi) / std::hypot(std::sinh(eta), std::cos(xi)));
				double       phi = std::atan(std::sinh(psi));
				for (int j = 0; j < 9; ++j)
					phi = std::atan(std::sinh(psi + eccentricity * std::atanh(eccentricity * std::sin(phi))));
				return {phi, std::atan2(std::sinh(eta), std::cos(xi))};
			}
		};
	}    // namespace cartography
	using TransverseMercator = cartography::Transverse<false>;
	using UTM                = cartography::Transverse<true>;

	namespace cartography
	{
		/// WGS84 two-standard-parallel conics with zero false offsets.
		template<bool EqualArea>
		class Conic : public Plane<Conic<EqualArea>>
		{
			using Base = Plane<Conic<EqualArea>>;
			friend Base;

		public:
			Conic(degrees<> lat, degrees<> lon, degrees<> parallel1, degrees<> parallel2)
			    : Base(lat, lon, latitude(parallel1.value()), latitude(parallel2.value()))
			{
				const double a = this->first, b = this->second;
				if (std::max(std::abs(a), std::abs(b)) >= pi / 2 || std::abs(a + b) < 1e-10 || !contains(this->origin, 0))
					throw std::invalid_argument("Invalid conic parameters");
				const double m1 = m(a), m2 = m(b);
				if constexpr (EqualArea)
				{
					m_n      = std::abs(a - b) < 1e-8 ? std::sin((a + b) / 2) : (m1 * m1 - m2 * m2) / (q(b) - q(a));
					m_factor = m1 * m1 + m_n * q(a);
				}
				else
				{
					m_n      = std::abs(a - b) < 1e-8 ? std::sin((a + b) / 2) : std::log(m1 / m2) / (isometric(b) - isometric(a));
					m_factor = m1 * std::exp(m_n * isometric(a));
				}
				m_radius = rho(this->origin);
			}

		private:
			double      m_n, m_factor, m_radius;
			static bool contains(double phi, double)
			{
				return std::abs(phi) < pi / 2;
			}
			static double m(double phi)
			{
				const double v = eccentricity * std::sin(phi);
				return std::cos(phi) / std::sqrt(1 - v * v);
			}
			static double q(double phi)
			{
				const double t = std::sin(phi), v = eccentricity * t;
				return (1 - eccentricity * eccentricity) * (t / (1 - v * v) + std::atanh(v) / eccentricity);
			}
			double rho(double phi) const
			{
				if constexpr (EqualArea)
					return radius * std::sqrt(m_factor - m_n * q(phi)) / m_n;
				return radius * m_factor * std::exp(-m_n * isometric(phi)) / m_n;
			}
			Offset forward(double phi, double lambda) const
			{
				const double r = rho(phi);
				return {r * std::sin(m_n * lambda), m_radius - r * std::cos(m_n * lambda)};
			}
			Angles inverse(double x, double y) const
			{
				const double sign = std::copysign(1.0, m_n);
				const double r    = sign * std::hypot(x, m_radius - y);
				if (!(r < rho(-pi / 2) && r > rho(pi / 2)))
					throw std::domain_error("Outside conic projection");
				double lo = -pi / 2, hi = pi / 2;
				for (int j = 0; j < 54; ++j)
				{
					const double mid = (lo + hi) / 2;
					if (rho(mid) > r)
						lo = mid;
					else
						hi = mid;
				}
				return {(lo + hi) / 2, std::atan2(sign * x, sign * (m_radius - y)) / m_n};
			}
		};
	}    // namespace cartography
	using LambertConformalConic = cartography::Conic<false>;
	using AlbersEqualArea       = cartography::Conic<true>;
}    // namespace coordinates
#include "worldprojections.h"
