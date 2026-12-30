// SPDX-License-Identifier: MIT
#pragma once

#include "angles.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <limits>
#include <numbers>
#include <stdexcept>

inline namespace coordinates
{
	using units::angle::degrees;
	using units::length::meters;

	// Horizontal locations carry a datum tag. Only the geodesic projections in
	// projection.h require a complete datum and the position conversion graph.
	inline namespace datums
	{
		struct WGS84_G1674;
	}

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
		constexpr GeographicLocation(degrees<> lat, degrees<> lon)
		    : m_latitude(lat)
		    , m_longitude(lon)
		{
		}
		[[nodiscard]] constexpr angles::Latitude latitude() const
		{
			return m_latitude;
		}
		[[nodiscard]] constexpr angles::Longitude longitude() const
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
		constexpr bool          within(double value, double limit = std::numeric_limits<double>::max())
		{
			return value >= -limit && value <= limit;
		}
		constexpr double wrap(double angle)
		{
			if (within(angle, pi))
				return angle;
			const double value = std::fmod(angle, 2 * pi);
			return value > pi ? value - 2 * pi : (value < -pi ? value + 2 * pi : value);
		}
		constexpr double latitude(double value)
		{
			if (!within(value, 90))
				throw std::domain_error("Latitude outside [-90, 90]");
			return value * rad;
		}
		constexpr double longitude(double value)
		{
			if (!within(value))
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
			explicit constexpr Plane(degrees<> lat, degrees<> lon, double a = 0, double b = 0)
			    : origin(latitude(lat.value()))
			    , meridian(longitude(lon.value()))
			    , first(a)
			    , second(b)
			{
			}
			double                       origin, meridian, first, second;
			[[nodiscard]] constexpr auto definition() const
			{
				return std::array{origin, meridian, first, second};
			}
			[[nodiscard]] constexpr const Projection& derived() const
			{
				return static_cast<const Projection&>(*this);
			}

		public:
			static constexpr bool wraps = true;
			class Point
			{
				friend class Plane;

			public:
				[[nodiscard]] constexpr meters<> easting() const
				{
					return meters<>(m_offset.east);
				}
				[[nodiscard]] constexpr meters<> northing() const
				{
					return meters<>(m_offset.north);
				}

			private:
				constexpr Point(Offset offset, const Plane& plane)
				    : m_offset(offset)
				    , m_definition(plane.definition())
				{
				}
				Offset                m_offset;
				std::array<double, 4> m_definition;
			};
			[[nodiscard]] constexpr degrees<> centralMeridian() const
			{
				return degrees<>(meridian / rad);
			}
			[[nodiscard]] constexpr bool visible(degrees<> lat, degrees<> lon) const
			{
				return within(lat.value(), 90) && within(lon.value()) && derived().contains(lat.value() * rad, wrap(longitude(lon.value()) - meridian));
			}
			[[nodiscard]] constexpr Point project(degrees<> lat, degrees<> lon) const
			{
				const double phi = latitude(lat.value()), lambda = wrap(longitude(lon.value()) - meridian);
				if (!derived().contains(phi, lambda))
					throw std::domain_error("Location outside projection domain");
				const auto result = derived().forward(phi, lambda);
				if (!within(result.east) || !within(result.north))
					throw std::domain_error("Nonfinite projected point");
				return Point(result, *this);
			}
			template<class Location>
			    requires std::same_as<typename Location::datum_type, Datum> && requires(const Location& p) {
				    p.latitude();
				    p.longitude();
			    }
			[[nodiscard]] constexpr Point project(const Location& p) const
			{
				return project(p.latitude().template to<degrees<>>(), p.longitude().template to<degrees<>>());
			}
			[[nodiscard]] constexpr GeographicLocation<Datum> unproject(const Point& p) const
			{
				if (p.m_definition != definition())
					throw std::invalid_argument("Mismatched projection parameters");
				return unproject(p.easting(), p.northing());
			}
			[[nodiscard]] constexpr GeographicLocation<Datum> unproject(meters<> east, meters<> north) const
			{
				if (!within(east.value()) || !within(north.value()))
					throw std::domain_error("Nonfinite plane coordinates");
				auto [phi, lambda] = derived().inverse(east.value(), north.value());
				if (!(within(phi, pi / 2 + 1e-12) && within(lambda, pi + 1e-12)))
					throw std::domain_error("Outside inverse projection");
				phi    = std::clamp(phi, -pi / 2, pi / 2);
				lambda = std::clamp(lambda, -pi, pi);
				if (!derived().contains(phi, lambda))
					throw std::domain_error("Outside projection domain");
				return GeographicLocation<Datum>(degrees<>(phi / rad), degrees<>(wrap(meridian + lambda) / rad));
			}

		protected:
			static constexpr bool contains(double, double)
			{
				return true;
			}
		};
	}    // namespace cartography

	namespace cartography
	{
		template<bool Ellipsoidal>
		class CylindricalConformal : public Plane<CylindricalConformal<Ellipsoidal>>
		{
			using Base = Plane<CylindricalConformal<Ellipsoidal>>;
			friend Base;

		public:
			explicit constexpr CylindricalConformal(degrees<> lon = degrees<>(0))
			    : Base(degrees<>(0), lon)
			{
			}

		private:
			static constexpr bool contains(double phi, double)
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
		explicit constexpr Equirectangular(degrees<> lon = degrees<>(0), degrees<> standardParallel = degrees<>(0))
		    : Plane(degrees<>(0), lon, cartography::latitude(standardParallel.value()))
		{
			if (first <= -cartography::pi / 2 || first >= cartography::pi / 2)
				throw std::invalid_argument("Polar standard parallel");
		}

	private:
		constexpr cartography::Offset forward(double phi, double lambda) const
		{
			return {cartography::radius * lambda * (first == 0 ? 1.0 : std::cos(first)), cartography::radius * phi};
		}
		constexpr cartography::Angles inverse(double x, double y) const
		{
			return {y / cartography::radius, x / (cartography::radius * (first == 0 ? 1.0 : std::cos(first)))};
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
				if (!within(r))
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
}    // namespace coordinates
