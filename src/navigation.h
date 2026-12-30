// SPDX-License-Identifier: MIT
#pragma once

#include "algorithm.h"
#include "positionGeodetic.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <tuple>

inline namespace coordinates
{
	namespace angles
	{
		/// Signed heading change, positive for a right turn.
		using Turn = units::kind<"turn_angle", units::angle::degrees<>>;
	}    // namespace angles

	namespace navigationDetail
	{
		template<class P>
		concept Geodetic = std::same_as<typename P::reference_frame, coordinateFrames::Geodetic3DFrame<typename P::datum_type>>;

		template<class T>
		concept SurfaceDistance = std::same_as<T, ranges::Geodesic> || std::convertible_to<T, meters<>>;

		template<class T>
		concept Radius = std::same_as<T, ranges::Euclidean> || std::convertible_to<T, meters<>>;

		template<class T>
		concept Course = std::same_as<T, angles::Azimuth> || std::convertible_to<T, degrees<>>;

		template<Geodetic P>
		using Ellipsoid = typename P::datum_type::reference_ellipsoid;

		// Bearings at a pole have no distinguished longitude. Work in radians internally.
		inline double latitude(const Geodetic auto& point)
		{
			if (!(std::abs(point.latitude().raw()) < 90 && std::isfinite(point.longitude().raw())))
				throw std::domain_error("Expected a finite route position away from the poles");
			return point.latitude().template to<radians<>>().value();
		}

		// A constant course is straight in longitude and isometric latitude.
		// Integrate the meridional radius over the interval itself to retain precision
		// when both points have almost the same latitude.
		template<Geodetic P>
		struct Rhumb
		{
			static constexpr double a  = Ellipsoid<P>::a().template to<double>();
			static constexpr double e2 = Ellipsoid<P>::e2().template to<double>();

			static double radius(double phi)
			{
				const double s = std::sin(phi), d = 1 - e2 * s * s;
				return a * (1 - e2) / (d * std::sqrt(d));
			}

			static double meridian(double from, double to)
			{
				if (from == to)
					return 0;
				// Symmetric twelve-point Gauss-Legendre quadrature.
				constexpr std::array nodes{0.12523340851146892,
				                           0.36783149899818019,
				                           0.58731795428661745,
				                           0.76990267419430469,
				                           0.90411725637047486,
				                           0.98156063424671925};
				constexpr std::array weights{0.24914704581340279,
				                             0.23349253653835481,
				                             0.20316742672306592,
				                             0.16007832854334623,
				                             0.10693932599531843,
				                             0.04717533638651183};
				const double         mid = (from + to) / 2, half = (to - from) / 2;
				double               sum = 0;
				for (std::size_t i = 0; i < nodes.size(); ++i)
				{
					const double d = half * nodes[i];
					sum += weights[i] * (radius(mid - d) + radius(mid + d));
				}
				return half * sum;
			}

			// Difference identities for asinh(tan(phi)) - e atanh(e sin(phi)).
			static double isometric(double from, double to)
			{
				const double e  = std::sqrt(e2);
				const double ds = 2 * std::cos((from + to) / 2) * std::sin((to - from) / 2);
				return std::asinh(ds / (std::cos(from) * std::cos(to))) - e * std::atanh(e * ds / (1 - e2 * std::sin(from) * std::sin(to)));
			}

			static double scale(double from, double to, double arc)
			{
				if (from != to)
					return arc / isometric(from, to);
				const double s = std::sin(from);
				return a * std::cos(from) / std::sqrt(1 - e2 * s * s);
			}

			static double latitudeAt(double start, double north)
			{
				constexpr double pole = std::numbers::pi / 2;
				if (north == 0)
					return start;
				if (std::abs(north) >= std::abs(meridian(start, std::copysign(pole, north))))
					throw std::domain_error("Rhumb reaches a pole");
				double phi = start + north / a;
				for (int i = 0; i < 8; ++i)
				{
					const double step = (meridian(start, phi) - north) / radius(phi);
					phi -= step;
					if (std::abs(step) < 1e-15 && std::abs(phi) < pole)
						return phi;
				}
				throw std::runtime_error("Rhumb latitude did not converge");
			}
		};

		template<Geodetic P>
		double longitudeSpan(const P& a, const P& b)
		{
			return radians<>(wrap180(b.longitude().template to<degrees<>>() - a.longitude().template to<degrees<>>())).value();
		}

		// Keep the inverse solver away from its spherical fallback near antipodes.
		template<Geodetic P>
		GeodesicInverseResult inverse(const P& start, const P& end)
		{
			const double phi1 = latitude(start), phi2 = latitude(end);
			const double cosine = std::sin(phi1) * std::sin(phi2) + std::cos(phi1) * std::cos(phi2) * std::cos(longitudeSpan(start, end));
			if (cosine <= -0.9993908270190958)    // cos(178 degrees)
				throw std::domain_error("Route endpoints too close to antipodes");
			return geodesicInverse(start, end);
		}

		template<Geodetic P>
		GeodesicInverseResult leg(const P& start, const P& end)
		{
			const auto line = inverse(start, end);
			if (!(line.distance().raw() > 0))
				throw std::domain_error("A route needs two distinct positions");
			return line;
		}

		template<Geodetic P>
		GeodesicDirectResult<P> advance(const P& start, angles::Azimuth course, double distance)
		{
			if (!(std::abs(distance) < std::numbers::pi * Ellipsoid<P>::b().template to<double>()))
				throw std::domain_error("Invalid distance along route");
			return geodesicDirect(start, course.to<degrees<>>(), meters<>(distance));
		}

		// Keep the exact horizontal endpoints, including the caller's choice
		// of +180 or -180 at the date line. The leg only changes horizontal position.
		template<Geodetic P>
		P waypoint(const P& start, const P& end, const GeodesicInverseResult& line, double distance)
		{
			if (distance == 0)
				return start;
			if (distance == line.distance().raw())
			{
				P point = end;
				point.setAltitude(std::get<2>(start.point()));
				point.setFrameData(start.frameData());
				return point;
			}
			return advance(start, line.initialBearing(), distance).destination();
		}

		// At each pair of trial points use the connecting geodesic as the common
		// axis. Its departure and arrival azimuths account for the change of north.
		// Intersect the tangent lines in this basis, then move on the ellipsoid.
		template<Geodetic P>
		std::optional<P> crossing(const P& first, angles::Azimuth course1, const P& second, angles::Azimuth course2, double maxFirst)
		{
			latitude(first);
			latitude(second);
			if (!(std::isfinite(course1.raw()) && std::isfinite(course2.raw())))
				throw std::domain_error("Nonfinite route bearing");
			const double     limit     = std::numbers::pi * Ellipsoid<P>::b().template to<double>() / 3;
			constexpr double tolerance = 1e-5;
			double           s = 0, t = 0;
			for (int i = 0; i < 16; ++i)
			{
				if (!(std::abs(s) < limit && std::abs(t) < limit))
					return {};
				const auto   a = advance(first, course1, s), b = advance(second, course2, t);
				const auto   line     = geodesicInverse(a.destination(), b.destination());
				const double distance = line.distance().raw();
				if (!(distance < limit))
					return {};
				const double alpha = a.finalBearing().template to<radians<>>().value() - line.initialBearing().template to<radians<>>().value();
				const double beta  = b.finalBearing().template to<radians<>>().value() - line.finalBearing().template to<radians<>>().value();
				const double det   = std::sin(beta - alpha);
				if (std::abs(det) < 1e-5)
					return {};
				const double ds = distance * std::sin(beta) / det;
				const double dt = distance * std::sin(alpha) / det;
				s += ds;
				t += dt;
				if (distance <= tolerance && std::max(std::abs(ds), std::abs(dt)) <= tolerance)
				{
					if (s < -tolerance || t < -tolerance || s > maxFirst + tolerance)
						return {};
					return a.destination();
				}
			}
			return {};
		}
	}    // namespace navigationDetail

	/// @brief Surface distance along the shorter constant-course path on the datum ellipsoid.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] ranges::Geodesic rhumbDistance(const P& from, const P& to)
	{
		using Model    = navigationDetail::Rhumb<P>;
		const double a = navigationDetail::latitude(from), b = navigationDetail::latitude(to);
		const double arc = Model::meridian(a, b);
		return meters<>(std::hypot(arc, Model::scale(a, b, arc) * navigationDetail::longitudeSpan(from, to)));
	}

	/// @brief Constant azimuth clockwise from north. A half-turn longitude tie goes east.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] angles::Azimuth rhumbBearing(const P& from, const P& to)
	{
		const double a = navigationDetail::latitude(from), b = navigationDetail::latitude(to);
		const double span = navigationDetail::longitudeSpan(from, to);
		if (a == b && span == 0)
			throw std::domain_error("Coincident points have no bearing");
		return wrap360(degrees<>(radians<>(std::atan2(span, navigationDetail::Rhumb<P>::isometric(a, b)))));
	}

	/// @brief Follow a rhumb without crossing a pole. Preserve the starting altitude and frame data.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] P rhumbDestination(const P& from, navigationDetail::Course auto bearing, navigationDetail::SurfaceDistance auto length)
	{
		using Model                  = navigationDetail::Rhumb<P>;
		const double           a     = navigationDetail::latitude(from);
		const auto             angle = wrap180(angles::Azimuth(bearing).template to<degrees<>>());
		const ranges::Geodesic distance(length);
		if (!(std::isfinite(angle.value()) && std::isfinite(distance.raw()) && distance.raw() >= 0))
			throw std::domain_error("Invalid rhumb course or distance");
		if (distance.raw() == 0)
			return from;
		const double azimuth = radians<>(angle).value();
		const double north   = std::abs(angle.value()) == 90 ? 0 : distance.raw() * std::cos(azimuth);
		const double east    = angle.value() == 180 ? 0 : distance.raw() * std::sin(azimuth);
		const double b       = Model::latitudeAt(a, north);
		const double delta   = east / Model::scale(a, b, Model::meridian(a, b));
		if (!std::isfinite(delta))
			throw std::domain_error("Invalid rhumb longitude");
		P point = from;
		point.setLatitude(degrees<>(radians<>(b)));
		point.setLongitude(wrap180(from.longitude().template to<degrees<>>() + degrees<>(radians<>(delta))));
		return point;
	}

	/// @brief Point at a signed surface distance along the directed geodesic, extended if necessary.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] P pointAlongTrack(const P& start, const P& end, navigationDetail::SurfaceDistance auto length)
	{
		return navigationDetail::waypoint(start, end, navigationDetail::leg(start, end), ranges::Geodesic(length).raw());
	}

	/// @brief Interpolate horizontally on the segment at a fraction in [0, 1].
	template<navigationDetail::Geodetic P>
	[[nodiscard]] P fractionAlongTrack(const P& start, const P& end, units::dimensionless<> fraction)
	{
		if (!(fraction.value() >= 0 && fraction.value() <= 1))
			throw std::domain_error("Fraction outside the route segment");
		const auto line = navigationDetail::leg(start, end);
		return navigationDetail::waypoint(start, end, line, line.distance().raw() * fraction.value());
	}

	/// Signed distances along a directed geodesic and to its right, and the nearest point on it.
	template<navigationDetail::Geodetic P>
	struct TrackProjection
	{
		ranges::Geodesic along, across;
		P                foot;
	};

	// Correct the along-track estimate with the component of the remaining
	// geodesic along the local tangent. At a foot that component vanishes.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] TrackProjection<P> projectOntoTrack(const P& point, const P& start, const P& end)
	{
		const auto   course    = navigationDetail::leg(start, end).initialBearing();
		const auto   radial    = navigationDetail::inverse(start, point);
		const double direction = radial.initialBearing().template to<radians<>>().value() - course.template to<radians<>>().value();
		const double limit     = std::numbers::pi * navigationDetail::Ellipsoid<P>::b().template to<double>() / 3;
		double       along     = radial.distance().raw() * std::cos(direction);
		for (int i = 0; i < 48; ++i)
		{
			const auto   foot       = navigationDetail::advance(start, course, along);
			const auto   separation = navigationDetail::inverse(foot.destination(), point);
			const double distance   = separation.distance().raw();
			if (!(distance < limit))
				throw std::domain_error("Outside the local track projection");
			const double angle = separation.initialBearing().template to<radians<>>().value() - foot.finalBearing().template to<radians<>>().value();
			const double step  = distance * std::cos(angle);
			if (std::abs(step) < 1e-6)
				return {meters<>(along), meters<>(distance * std::sin(angle)), foot.destination()};
			along += step;
		}
		throw std::runtime_error("Track projection did not converge");
	}

	/// @brief Signed offset from a directed geodesic, positive on the right.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] ranges::Geodesic crossTrackDistance(const P& point, const P& start, const P& end)
	{
		return projectOntoTrack(point, start, end).across;
	}

	/// @brief Signed distance from the start to the perpendicular foot on the extended geodesic.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] ranges::Geodesic alongTrackDistance(const P& point, const P& start, const P& end)
	{
		return projectOntoTrack(point, start, end).along;
	}

	/// @brief Unique local crossing of two forward geodesics, if resolved.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] std::optional<P> intersection(const P& first, navigationDetail::Course auto course1, const P& second, navigationDetail::Course auto course2)
	{
		return navigationDetail::crossing(first, angles::Azimuth(course1), second, angles::Azimuth(course2), std::numeric_limits<double>::infinity());
	}

	/// @brief Crossing of a forward radial with the finite segment from start to end.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] std::optional<P> radialIntercept(const P& fix, navigationDetail::Course auto bearing, const P& start, const P& end)
	{
		const auto leg = navigationDetail::inverse(start, end);
		if (leg.distance().raw() == 0)
			return {};
		return navigationDetail::crossing(start, leg.initialBearing(), fix, angles::Azimuth(bearing), leg.distance().raw());
	}

	/// @brief Coordinated level-turn radius. Opposite banks at the same speed give the same radius.
	[[nodiscard]] inline ranges::Euclidean turnRadius(units::velocity::meters_per_second<> speed, degrees<> bank)
	{
		if (!(speed.value() > 0 && std::isfinite(speed.value()) && std::abs(bank.value()) > 0 && std::abs(bank.value()) < 90))
			throw std::domain_error("Use positive speed and nonzero bank below 90 degrees");
		const units::acceleration::meters_per_second_squared<> g = units::acceleration::standard_gravity<>(1);
		return meters<>(speed * speed / (g * std::tan(std::abs(radians<>(bank).value()))));
	}

	/// The tangent points and circle centre of a fly-by in the local azimuthal
	/// equidistant plane at the fix. Angle and length describe the planar arc.
	template<navigationDetail::Geodetic P>
	struct TurnArc
	{
		P                 entry, center, exit;
		angles::Turn      angle;
		ranges::Euclidean length;
	};

	/// @brief Fit a circle tangent to both legs. A straight course, reversal or
	/// insufficient leg length has no unique fly-by of the requested radius.
	template<navigationDetail::Geodetic P>
	[[nodiscard]] std::optional<TurnArc<P>> turnArc(const P& start, const P& fix, const P& end, navigationDetail::Radius auto radius)
	{
		const double r = ranges::Euclidean(radius).raw();
		if (!(r > 0 && std::isfinite(r)))
			throw std::domain_error("Invalid turn radius");
		const auto   inbound = navigationDetail::leg(start, fix), outbound = navigationDetail::leg(fix, end);
		const auto   course = inbound.finalBearing().template to<degrees<>>();
		const auto   angle  = wrap180(outbound.initialBearing().template to<degrees<>>() - course);
		const double sweep  = std::abs(radians<>(angle).value());
		if (sweep <= 1e-12 || sweep >= std::numbers::pi - 1e-12)
			return {};
		const double setback = r * std::tan(sweep / 2);
		if (setback > std::min(inbound.distance().raw(), outbound.distance().raw()))
			return {};
		const auto bisector = course + angle / 2 + degrees<>(std::copysign(90.0, angle.value()));
		return TurnArc<P>{navigationDetail::advance(fix, inbound.finalBearing(), -setback).destination(),
		                  navigationDetail::advance(fix, bisector, r / std::cos(sweep / 2)).destination(),
		                  navigationDetail::advance(fix, outbound.initialBearing(), setback).destination(),
		                  angle,
		                  meters<>(r * sweep)};
	}
}    // namespace coordinates
