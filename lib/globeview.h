// SPDX-License-Identifier: MIT
#pragma once

#include "geodesicdetail.h"
#include <cmath>
#include <limits>
#include <numbers>

inline namespace coordinates
{
	/// A north-up, orthographic view of an ellipsoid of revolution. No display, units
	/// or file dependencies. Coordinates are geodetic degrees and ellipsoid metres.
	class GlobeView
	{
	public:
		struct Projection
		{
			double east, north, depth;    ///< In equatorial radii from the body's centre. Positive depth faces the viewer.
			bool   visible;
		};

		struct Location
		{
			double latitude, longitude;
			bool   valid;
		};

		/// The camera looks against the outward geodetic normal at (latitude, longitude).
		/// The body centre projects to the origin. A surface point with that same latitude
		/// and longitude need not do so on an ellipsoid. Both radii must be positive.
		GlobeView(double latitude, double longitude, double equatorial, double polar)
		    : m_longitude(std::remainder(longitude, 360.0))
		    , m_a(equatorial)
		    , m_b(polar)
		    , m_ratio(polar / equatorial)
		    , m_square(m_ratio * m_ratio)
		    , m_sin(std::sin(latitude * rad))
		    , m_cos(std::cos(latitude * rad))
		    , m_limb(m_sin * m_sin + m_square * m_cos * m_cos)
		    , m_tilt((m_square - 1.0) * m_sin * m_cos / m_limb)
		    , m_valid(std::abs(latitude) <= 90 && std::isfinite(longitude) && m_a > 0 && m_b > 0 && m_square > 0 && std::isfinite(m_square))
		{
		}

		/// Project a point and test occlusion by the reference body. Elevated
		/// features can remain visible beyond the horizon of their ground point.
		[[nodiscard]] Projection project(double latitude, double longitude, double height = 0) const
		{
			if (!m_valid || !(std::abs(latitude) <= 90) || !std::isfinite(longitude) || !std::isfinite(height))
				return {};
			const double phi = latitude * rad, delta = (longitude - m_longitude) * rad;
			const double s = std::sin(phi), c = std::cos(phi);
			const double normal     = 1 / std::sqrt(c * c + m_square * s * s);
			const double horizontal = (normal + height / m_a) * c;
			const double x          = horizontal * std::cos(delta);
			const double east       = horizontal * std::sin(delta);
			const double z          = (normal * m_square + height / m_a) * s;
			const double north      = z * m_cos - x * m_sin;
			const double depth      = x * m_cos + z * m_sin;
			// The closest point of this ray to the centre, measured in scaled
			// ellipsoid coordinates, is at depth m_tilt*north, not generally zero.
			const bool visible = height >= 0 && (depth >= m_tilt * north - tolerance || disk(east, north) < -tolerance);
			return {east, north, depth, visible};
		}

		/// Intersect the viewing ray with the near surface. The ellipsoid normal
		/// at the intersection gives geodetic latitude directly, even at the limb.
		[[nodiscard]] Location pick(double east, double north) const
		{
			const double inside = disk(east, north);
			if (!m_valid || !(inside >= -tolerance))
				return {};
			const double depth      = m_tilt * north + m_ratio * std::sqrt((inside > 0 ? inside : 0) / m_limb);
			const double x          = depth * m_cos - north * m_sin;
			const double z          = depth * m_sin + north * m_cos;
			const double horizontal = std::sqrt(x * x + east * east);
			const double lon        = horizontal > tolerance ? std::remainder(m_longitude + std::atan2(east, x) / rad, 360.0) : m_longitude;
			return {std::atan2(z, horizontal * m_square) / rad, lon, true};
		}

		/// Shortest ellipsoidal surface distance in metres. Returns NaN for invalid
		/// input or if Vincenty's iteration fails near the antipode.
		[[nodiscard]] double distance(double lat1, double lon1, double lat2, double lon2) const
		{
			constexpr double invalid = std::numeric_limits<double>::quiet_NaN();
			if (!m_valid || !(std::abs(lat1) <= 90 && std::abs(lat2) <= 90) || !std::isfinite(lon1) || !std::isfinite(lon2))
				return invalid;
			const auto solution = geodesicDetail::vincentyInverse(lat1 * rad, lat2 * rad, std::remainder(lon2 - lon1, 360.0) * rad, m_a, m_b, 1 - m_ratio);
			return solution.converged ? solution.distance : invalid;
		}

		/// Local apparent solar time in [0,24) hours of the body's solar day.
		/// The subsolar meridian is noon, with longitude increasing eastward.
		[[nodiscard]] static double solarTime(double longitude, double subsolarLongitude)
		{
			const double hours = 12 + std::remainder(longitude - subsolarLongitude, 360.0) / 15;
			return hours >= 24 ? 0 : hours;
		}

	private:
		static constexpr double rad       = std::numbers::pi / 180;
		static constexpr double tolerance = 32 * std::numeric_limits<double>::epsilon();
		double                  m_longitude, m_a, m_b, m_ratio, m_square, m_sin, m_cos, m_limb, m_tilt;
		bool                    m_valid;

		[[nodiscard]] double disk(double east, double north) const
		{
			return 1 - east * east - north * north / m_limb;
		}
	};
}    // namespace coordinates
