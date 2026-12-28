// SPDX-License-Identifier: MIT
#pragma once

#include "algorithm.h"
#include "datum.h"
#include "positionGeodetic.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>

inline namespace coordinates
{
	enum class Hemisphere
	{
		North,
		South
	};
	/// A horizontal location. An inverse map cannot recover altitude.
	template<class Datum>
	class GeographicLocation
	{
	public:
		using datum_type = Datum;
		GeographicLocation(degrees<> lat, degrees<> lon)
		    : m_latitude(lat)
		    , m_longitude(lon)
		{
		}
		[[nodiscard]] angles::Latitude latitude() const
		{
			return m_latitude;
		}
		[[nodiscard]] angles::Longitude longitude() const
		{
			return m_longitude;
		}

	private:
		angles::Latitude  m_latitude;
		angles::Longitude m_longitude;
	};

	namespace cartography
	{
		inline constexpr double pi           = std::numbers::pi;
		inline constexpr double rad          = pi / 180.0;
		inline constexpr double radius       = 6378137.0;
		inline constexpr double eccentricity = 0.08181919084262149;
		inline double           wrap(double angle)
		{
			const double value = std::fmod(angle, 2 * pi);
			return value > pi ? value - 2 * pi : (value < -pi ? value + 2 * pi : value);
		}
		inline double latitude(double value)
		{
			if (!(std::abs(value) <= 90))
				throw std::domain_error("Latitude outside [-90, 90]");
			return value * rad;
		}
		inline double longitude(double value)
		{
			if (!std::isfinite(value))
				throw std::domain_error("Nonfinite longitude");
			return wrap(value * rad);
		}
		struct Offset
		{
			double east, north;
		};
		struct Angles
		{
			double phi, lambda;
		};

		/// A point carries the parameters needed to distinguish two projections of the same type.
		template<class Projection, class Datum = WGS84_G1674>
		class Plane
		{
		protected:
			explicit Plane(degrees<> lat, degrees<> lon, double a = 0, double b = 0)
			    : origin(latitude(lat.value()))
			    , meridian(longitude(lon.value()))
			    , first(a)
			    , second(b)
			{
			}
			double             origin, meridian, first, second;
			[[nodiscard]] auto definition() const
			{
				return std::array{origin, meridian, first, second};
			}
			[[nodiscard]] const Projection& derived() const
			{
				return static_cast<const Projection&>(*this);
			}

		public:
			static constexpr bool wraps = true;
			class Point
			{
				friend class Plane;

			public:
				[[nodiscard]] meters<> easting() const
				{
					return meters<>(m_offset.east);
				}
				[[nodiscard]] meters<> northing() const
				{
					return meters<>(m_offset.north);
				}

			private:
				Point(Offset offset, const Plane& plane)
				    : m_offset(offset)
				    , m_definition(plane.definition())
				{
				}
				Offset                m_offset;
				std::array<double, 4> m_definition;
			};
			[[nodiscard]] degrees<> centralMeridian() const
			{
				return degrees<>(meridian / rad);
			}
			[[nodiscard]] bool visible(degrees<> lat, degrees<> lon) const
			{
				return std::abs(lat.value()) <= 90 && std::isfinite(lon.value()) &&
				       derived().contains(lat.value() * rad, wrap(longitude(lon.value()) - meridian));
			}
			[[nodiscard]] Point project(degrees<> lat, degrees<> lon) const
			{
				const double phi = latitude(lat.value()), lambda = wrap(longitude(lon.value()) - meridian);
				if (!derived().contains(phi, lambda))
					throw std::domain_error("Location outside projection domain");
				const auto result = derived().forward(phi, lambda);
				if (!std::isfinite(result.east) || !std::isfinite(result.north))
					throw std::domain_error("Nonfinite projected point");
				return Point(result, *this);
			}
			template<class Location>
			    requires std::same_as<typename Location::datum_type, Datum> && requires(const Location& p) {
				    p.latitude();
				    p.longitude();
			    }
			[[nodiscard]] Point project(const Location& p) const
			{
				return project(p.latitude().template to<degrees<>>(), p.longitude().template to<degrees<>>());
			}
			[[nodiscard]] GeographicLocation<Datum> unproject(const Point& p) const
			{
				if (p.m_definition != definition())
					throw std::invalid_argument("Mismatched projection parameters");
				return unproject(p.easting(), p.northing());
			}
			[[nodiscard]] GeographicLocation<Datum> unproject(meters<> east, meters<> north) const
			{
				if (!std::isfinite(east.value()) || !std::isfinite(north.value()))
					throw std::domain_error("Nonfinite plane coordinates");
				auto [phi, lambda] = derived().inverse(east.value(), north.value());
				if (!(std::abs(phi) <= pi / 2 + 1e-12 && std::abs(lambda) <= pi + 1e-12))
					throw std::domain_error("Outside inverse projection");
				phi    = std::clamp(phi, -pi / 2, pi / 2);
				lambda = std::clamp(lambda, -pi, pi);
				if (!derived().contains(phi, lambda))
					throw std::domain_error("Outside projection domain");
				return GeographicLocation<Datum>(degrees<>(phi / rad), degrees<>(wrap(meridian + lambda) / rad));
			}

		protected:
			static bool contains(double, double)
			{
				return true;
			}
		};
	}    // namespace cartography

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
		template<bool Ellipsoidal>
		class CylindricalConformal : public Plane<CylindricalConformal<Ellipsoidal>>
		{
			using Base = Plane<CylindricalConformal<Ellipsoidal>>;
			friend Base;

		public:
			explicit CylindricalConformal(degrees<> lon = degrees<>(0))
			    : Base(degrees<>(0), lon)
			{
			}

		private:
			static bool contains(double phi, double)
			{
				return std::abs(phi) < pi / 2;
			}
			static Offset forward(double phi, double lambda)
			{
				double psi = std::asinh(std::tan(phi));
				if constexpr (Ellipsoidal)
					psi -= eccentricity * std::atanh(eccentricity * std::sin(phi));
				return {radius * lambda, radius * psi};
			}
			static Angles inverse(double x, double y)
			{
				const double psi = y / radius;
				double       phi = std::atan(std::sinh(psi));
				if constexpr (Ellipsoidal)
				{
					for (int i = 0; i < 10; ++i)
					{
						const double next = std::atan(std::sinh(psi + eccentricity * std::atanh(eccentricity * std::sin(phi))));
						if (std::abs(next - phi) < 1e-14)
							return {next, x / radius};
						phi = next;
					}
					throw std::runtime_error("Mercator inverse failed to converge");
				}
				return {phi, x / radius};
			}
		};
	}    // namespace cartography

	using Mercator    = cartography::CylindricalConformal<true>;
	using WebMercator = cartography::CylindricalConformal<false>;

	/// Equidistant cylindrical on the WGS84 semi-major sphere.
	class Equirectangular : public cartography::Plane<Equirectangular>
	{
		friend class cartography::Plane<Equirectangular>;

	public:
		explicit Equirectangular(degrees<> lon = degrees<>(0), degrees<> standardParallel = degrees<>(0))
		    : Plane(degrees<>(0), lon, cartography::latitude(standardParallel.value()))
		{
			if (std::abs(first) >= cartography::pi / 2)
				throw std::invalid_argument("Polar standard parallel");
		}

	private:
		cartography::Offset forward(double phi, double lambda) const
		{
			return {cartography::radius * lambda * std::cos(first), cartography::radius * phi};
		}
		cartography::Angles inverse(double x, double y) const
		{
			return {y / cartography::radius, x / (cartography::radius * std::cos(first))};
		}
	};
}    // namespace coordinates

inline namespace coordinates
{
	namespace cartography
	{
		enum class Aspect
		{
			Orthographic,
			Gnomonic,
			Stereographic,
			Lambert
		};

		/// Spherical, centred views on the WGS84 semi-major sphere. Only the
		/// orthographic and gnomonic views discard the far hemisphere.
		template<Aspect Mode>
		class Azimuthal : public Plane<Azimuthal<Mode>>
		{
			using Base = Plane<Azimuthal<Mode>>;
			friend Base;

		public:
			static constexpr bool wraps = false;
			explicit Azimuthal(Hemisphere pole, degrees<> lon = degrees<>(0))
			    : Azimuthal(degrees<>(pole == Hemisphere::North ? 90 : -90), lon)
			{
			}
			Azimuthal(degrees<> lat, degrees<> lon)
			    : Base(lat, lon)
			    , s(std::sin(this->origin))
			    , c(std::cos(this->origin))
			{
			}

		private:
			double s, c;
			double cosine(double phi, double lambda) const
			{
				return s * std::sin(phi) + c * std::cos(phi) * std::cos(lambda);
			}
			bool contains(double phi, double lambda) const
			{
				const double t = cosine(phi, lambda);
				if constexpr (Mode == Aspect::Orthographic)
					return t >= -1e-15;
				if constexpr (Mode == Aspect::Gnomonic)
					return t > 1e-14;
				return t > -1 + 1e-14;
			}
			Offset forward(double phi, double lambda) const
			{
				const double t = cosine(phi, lambda);
				double       k = radius;
				if constexpr (Mode == Aspect::Gnomonic)
					k /= t;
				if constexpr (Mode == Aspect::Stereographic)
					k *= 2 / (1 + t);
				if constexpr (Mode == Aspect::Lambert)
					k *= std::sqrt(2 / (1 + t));
				return {k * std::cos(phi) * std::sin(lambda), k * (c * std::sin(phi) - s * std::cos(phi) * std::cos(lambda))};
			}
			Angles inverse(double x, double y) const
			{
				const double r = std::hypot(x, y);
				if (!std::isfinite(r))
					throw std::domain_error("Nonfinite radius");
				if (r == 0)
					return {this->origin, 0};
				double angle = 0;
				if constexpr (Mode == Aspect::Gnomonic)
					angle = std::atan(r / radius);
				if constexpr (Mode == Aspect::Stereographic)
					angle = 2 * std::atan(r / (2 * radius));
				if constexpr (Mode == Aspect::Lambert)
					angle = 2 * std::asin(r / (2 * radius));
				if constexpr (Mode == Aspect::Orthographic)
				{
					if (r > radius * (1 + 1e-15))
						throw std::domain_error("Outside visible hemisphere");
					angle = std::asin(std::min(1.0, r / radius));
				}
				const double a = std::sin(angle), b = std::cos(angle);
				return {std::asin(std::clamp(s * b + c * a * (y / r), -1.0, 1.0)), std::atan2((x / r) * a, c * b - s * a * (y / r))};
			}
		};
	}    // namespace cartography

	using Orthographic              = cartography::Azimuthal<cartography::Aspect::Orthographic>;
	using Gnomonic                  = cartography::Azimuthal<cartography::Aspect::Gnomonic>;
	using Stereographic             = cartography::Azimuthal<cartography::Aspect::Stereographic>;
	using LambertAzimuthalEqualArea = cartography::Azimuthal<cartography::Aspect::Lambert>;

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
