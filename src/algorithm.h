//--------------------------------------------------------------------------------------------------
//
//	Coordinates: A compile-time c++23 coordinate conversion library based on `units`
//
//--------------------------------------------------------------------------------------------------
//
// The MIT License (MIT)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software
// and associated documentation files (the "Software"), to deal in the Software without
// restriction, including without limitation the rights to use, copy, modify, merge, publish,
// distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
// Software is furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all copies or
// substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
// BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
// NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
// DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
// FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
//--------------------------------------------------------------------------------------------------
//
// Copyright (c) 2016 Nic Holthaus
//
//--------------------------------------------------------------------------------------------------

#ifndef algorithm_h
#define algorithm_h

//------------------------
//	INCLUDES
//------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <stdexcept>
#include <utility>
#include <vector>

#include <units.h>

#include "abstractTile.h"
#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED && (defined(__cpp_rtti) || defined(_CPPRTTI))
#	include "dtedTile.h"
#	include <typeinfo>
#endif
#include "point.h"
#include "parallel.h"

#include "ellipsoid.h"
#include "geodesicDirectResult.h"
#include "geodesicInverseResult.h"
#include "intersection.h"

#include "coordinates_fwd.h"

//------------------------
//	ALGORITHMS
//------------------------
inline namespace coordinates
{

	using namespace units::literals;

	/**
	 * @brief		Tests whether a point is null
	 * @details		A point is null if all of its values are (0,0,0)
	 * @param[in]	point	Point to test
	 * @returns		true if <i>point</i> is null, false otherwise.
	 */
	template<class Point>
	bool isNull(const Point& point)
	{
		static_assert(coordinates::is_point<Point>, "Template parameter `Point` does not satisfy the `point` concept.");

		auto x  = std::get<0>(point.point());
		auto y  = std::get<1>(point.point());
		auto z  = std::get<2>(point.point());
		auto x0 = std::get<0>(point.frameData().origin);
		auto y0 = std::get<1>(point.frameData().origin);
		auto z0 = std::get<2>(point.frameData().origin);

		return (x == decltype(x)(0) && y == decltype(y)(0) && z == decltype(z)(0) && x0 == decltype(x0)(0) && y0 == decltype(y0)(0) && z0 == decltype(z0)(0));
	}

	namespace algorithmDetail
	{
		// Compare the stored Cartesian components first. A fused multiply-subtract in the
		// frame conversion can otherwise leave a nonzero residual even for identical points.
		template<class Units>
		[[nodiscard]] bool withinTolerance(meters<> lhs, meters<> rhs, Units tolerance)
		{
			if (lhs.raw() == rhs.raw())
				return std::isfinite(lhs.raw()) && 0.0_m <= tolerance;
			return abs(lhs - rhs) <= tolerance;
		}

		[[nodiscard]] inline bool withinAngle(degrees<> lhs, degrees<> rhs, degrees<> tolerance, bool circular)
		{
			if (!std::isfinite(lhs.raw()) || !std::isfinite(rhs.raw()) || !(tolerance.raw() >= 0.0))
				return false;

			// Compare endpoints to preserve inclusive bounds on nearby decimal degrees,
			// including a short arc across the antimeridian or through north.
			const double lo = std::min(lhs.raw(), rhs.raw());
			const double hi = std::max(lhs.raw(), rhs.raw());
			if (!circular || hi - lo <= 180.0)
				return hi <= lo + tolerance.raw();

			const double turns = 360.0 * std::round((hi - lo) / 360.0);
			return hi >= turns + (lo - tolerance.raw()) && hi <= turns + (lo + tolerance.raw());
		}
	}    // namespace algorithmDetail

	template<class Units, class PointLhs, class PointRhs>
	    requires units::traits::is_unit_v<Units>
	bool isSame(const PointLhs& lhs, const PointRhs& rhs, Units tolerance = Units{0.0})
	{
		static_assert(coordinates::is_point<PointLhs>, "Template parameter `PointLhs` does not satisfy the `point` concept.");
		static_assert(coordinates::is_point<PointRhs>, "Template parameter `PointRhs` does not satisfy the `point` concept.");
		static_assert(coordinates::is_convertible_point<PointLhs, PointRhs>, "No known conversion between types `PointLhs` and `PointRhs`.");

		// if the origins match, perform a direct comparison
		if (lhs.frameData() == rhs.frameData())
		{
			// convert both points to the nearest frame of reference which is Cartesian.
			using LCA =
			        least_common_cartesian_ancestor<typename point_traits<PointLhs>::reference_frame, typename point_traits<PointRhs>::reference_frame>::type;

			auto l = convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData());
			auto r = convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData());

			auto x0 = std::get<0>(l);
			auto y0 = std::get<1>(l);
			auto z0 = std::get<2>(l);
			auto x1 = std::get<0>(r);
			auto y1 = std::get<1>(r);
			auto z1 = std::get<2>(r);

			using algorithmDetail::withinTolerance;
			return withinTolerance(x0, x1, tolerance) && withinTolerance(y0, y1, tolerance) && withinTolerance(z0, z1, tolerance);
		}
		// otherwise, convert to ECEF
		else
		{
			using BaseFrame = lowest_base_frame<typename point_traits<PointLhs>::reference_frame>::type;

			CartesianTuple l = convert<typename point_traits<PointLhs>::reference_frame, BaseFrame>(lhs.point(), lhs.frameData(), lhs.frameData());
			CartesianTuple r = convert<typename point_traits<PointRhs>::reference_frame, BaseFrame>(rhs.point(), rhs.frameData(), rhs.frameData());

			auto x0 = std::get<0>(l);
			auto y0 = std::get<1>(l);
			auto z0 = std::get<2>(l);
			auto x1 = std::get<0>(r);
			auto y1 = std::get<1>(r);
			auto z1 = std::get<2>(r);

			using algorithmDetail::withinTolerance;
			return withinTolerance(x0, x1, tolerance) && withinTolerance(y0, y1, tolerance) && withinTolerance(z0, z1, tolerance);
		}
	}

	/**
	 * @brief		Compares points using inclusive, nonnegative bounds in the axes of tolerance.
	 * @details		The tolerance supplies the axes and optional local origin. Each point keeps
	 *				its observation date. Longitude and azimuth use the shortest arc.
	 */
	template<is_point PointLhs, is_point PointRhs, is_point PointTol>
	bool isSame(const PointLhs& lhs, const PointRhs& rhs, const PointTol& tolerance)
	{
		using Frame = typename point_traits<PointTol>::reference_frame;
		using Tuple = typename frame_traits<Frame>::tuple_type;

		auto axes = tolerance.frameData();
		if constexpr (is_local_frame<Frame> && requires { tolerance.hasOrigin(); })
		{
			// A bare ENU/NED/AER limit inherits an unambiguous local origin in its own datum.
			// An explicit origin, even (0,0,0), always wins.
			using Left  = typename point_traits<PointLhs>::reference_frame;
			using Right = typename point_traits<PointRhs>::reference_frame;
			using Datum = typename frame_traits<Frame>::datum_type;
			constexpr bool left  = is_local_frame<Left> && std::same_as<typename frame_traits<Left>::datum_type, Datum>;
			constexpr bool right = is_local_frame<Right> && std::same_as<typename frame_traits<Right>::datum_type, Datum>;
			if (!tolerance.hasOrigin())
			{
				if constexpr (left && right)
				{
					if (lhs.frameData().origin == rhs.frameData().origin)
						axes.origin = lhs.frameData().origin;
				}
				else if constexpr (left)
					axes.origin = lhs.frameData().origin;
				else if constexpr (right)
					axes.origin = rhs.frameData().origin;
			}
		}

		// Project the positions into the requested axes. Only change units on the bounds.
		const auto project = [&axes]<class P>(const P& point)
		{
			axes.date = point.frameData().date;
			return convert<typename point_traits<P>::reference_frame, Frame>(point.point(), point.frameData(), axes);
		};
		const auto& [x0, y0, z0] = project(lhs);
		const auto& [x1, y1, z1] = project(rhs);
		const auto& [dx, dy, dz] = Tuple(tolerance.point());

		using algorithmDetail::withinTolerance;
		if constexpr (std::convertible_to<Tuple, SphericalTuple>)
		{
			constexpr bool azimuthFirst = std::derived_from<Frame, coordinateFrames::AERFrame<typename frame_traits<Frame>::datum_type>>;
			using algorithmDetail::withinAngle;
			return withinAngle(x0, x1, dx, azimuthFirst) && withinAngle(y0, y1, dy, !azimuthFirst) && withinTolerance(z0, z1, dz);
		}
		else
			return withinTolerance(x0, x1, dx) && withinTolerance(y0, y1, dy) && withinTolerance(z0, z1, dz);
	}

	/**
	 * @brief		Calculates the distance between two points.
	 * @details		The distance calculated is the straight-line slant range <i>from</i> lhs <i>to</i> rhs.
	 * @param[in]	lhs	Point the calculate the distance <i>from</i>.
	 * @param[in]	rhs	Point to calculate the distance <i>to</i>.
	 * @returns		distance between the two points, in units of `distance_unit`, which defaults to
	 *				meters.
	 */
	template<class PointLhs, class PointRhs, class distance_unit = meters<>>
	distance_unit distance(const PointLhs& lhs, const PointRhs& rhs)
	{
		static_assert(is_point<PointLhs>, "Template parameter `PointLhs` does not satisfy the `point` concept.");
		static_assert(is_point<PointRhs>, "Template parameter `PointRhs` does not satisfy the `point` concept.");
		static_assert(is_convertible_point<PointLhs, PointRhs>, "No known conversion between types `PointLhs` and `PointRhs`.");

		// if the origins match, perform a direct comparison
		if (lhs.frameData() == rhs.frameData())
		{
			// convert both points to the nearest frame of reference which is Cartesian.
			using LCA =
			        least_common_cartesian_ancestor<typename point_traits<PointLhs>::reference_frame, typename point_traits<PointRhs>::reference_frame>::type;

			auto l = convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData());
			auto r = convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData());

			distance_unit x0 = std::get<0>(l);
			distance_unit y0 = std::get<1>(l);
			distance_unit z0 = std::get<2>(l);
			distance_unit x1 = std::get<0>(r);
			distance_unit y1 = std::get<1>(r);
			distance_unit z1 = std::get<2>(r);

			// 3-D distance formula
			return sqrt(pow<2>(x1 - x0) + pow<2>(y1 - y0) + pow<2>(z1 - z0));
		}
		// otherwise, convert to ECEF
		else
		{
			// convert both points to the nearest frame of reference which is Cartesian.
			using LCA = lowest_base_frame<typename point_traits<PointLhs>::reference_frame>::type;

			auto l = convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData());
			auto r = convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData());

			distance_unit x0 = std::get<0>(l);
			distance_unit y0 = std::get<1>(l);
			distance_unit z0 = std::get<2>(l);
			distance_unit x1 = std::get<0>(r);
			distance_unit y1 = std::get<1>(r);
			distance_unit z1 = std::get<2>(r);

			// 3-D distance formula
			return sqrt(pow<2>(x1 - x0) + pow<2>(y1 - y0) + pow<2>(z1 - z0));
		}
	}

	/**
	 * @brief		Calculates the squared straight-line distance between two points.
	 * @details		The squared straight-line (slant) distance from lhs to rhs, skipping the square root of
	 *				`distance`. For relative comparisons (nearest-neighbour, range gating) the square root is
	 *				wasted work; comparing squared distances against a squared threshold gives the same ordering
	 *				at lower cost. The result is an area (`distance_unit` squared, e.g. `m^2`).
	 * @tparam		PointLhs		point type to measure from.
	 * @tparam		PointRhs		point type to measure to.
	 * @tparam		distance_unit	length unit the points are reduced to before squaring; defaults to meters.
	 * @param[in]	lhs	Point to calculate the distance from.
	 * @param[in]	rhs	Point to calculate the distance to.
	 * @return		squared distance between the two points, as an area.
	 */
	template<class PointLhs, class PointRhs, class distance_unit = meters<>>
	auto distanceSquared(const PointLhs& lhs, const PointRhs& rhs) -> decltype(pow<2>(distance_unit{}))
	{
		static_assert(is_point<PointLhs>, "Template parameter `PointLhs` does not satisfy the `point` concept.");
		static_assert(is_point<PointRhs>, "Template parameter `PointRhs` does not satisfy the `point` concept.");
		static_assert(is_convertible_point<PointLhs, PointRhs>, "No known conversion between types `PointLhs` and `PointRhs`.");

		// Reduce both points to their nearest common Cartesian frame, then sum the squared axis differences.
		// A matching frame origin permits the nearest cartesian ancestor; otherwise both route through ECEF.
		const auto squaredSeparation = [](const auto& l, const auto& r) -> decltype(pow<2>(distance_unit{}))
		{
			const distance_unit x0 = std::get<0>(l), y0 = std::get<1>(l), z0 = std::get<2>(l);
			const distance_unit x1 = std::get<0>(r), y1 = std::get<1>(r), z1 = std::get<2>(r);
			return pow<2>(x1 - x0) + pow<2>(y1 - y0) + pow<2>(z1 - z0);
		};

		if (lhs.frameData() == rhs.frameData())
		{
			using LCA =
			        least_common_cartesian_ancestor<typename point_traits<PointLhs>::reference_frame, typename point_traits<PointRhs>::reference_frame>::type;
			return squaredSeparation(convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData()),
			                         convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData()));
		}

		using LCA = lowest_base_frame<typename point_traits<PointLhs>::reference_frame>::type;
		return squaredSeparation(convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData()),
		                         convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData()));
	}

	/**
	 * @brief		Calculates the magnitude of a point/vector
	 * @details
	 * @param[in]	point	Point to calculate the magnitude of
	 * @returns		magnitude in units of
	 */
	template<class Point>
	auto magnitude(const Point& point) -> std::decay_t<decltype(std::get<2>(point.point()))>
	{
		static_assert(is_point<Point>, "Template parameter `Point` does not satisfy the `point` concept.");

		// convert both points to the nearest frame of reference which is Cartesian.
		using LCA = least_common_cartesian_ancestor<typename point_traits<Point>::reference_frame, typename point_traits<Point>::reference_frame>::type;

		auto p = convert<typename point_traits<Point>::reference_frame, LCA>(point.point(), point.frameData());

		auto x = std::get<0>(p);
		auto y = std::get<1>(p);
		auto z = std::get<2>(p);

		// 3-D distance formula
		return sqrt(pow<2>(x) + pow<2>(y) + pow<2>(z));
	}

	/**
	 * @brief		Calculates the dot product between two points.
	 * @details		https://en.wikipedia.org/wiki/Dot_product
	 * @param[in]	lhs	left-hand side point.
	 * @param[in]	rhs right-hand side point.
	 * @returns		dot product of lhs and rhs (wrt to the origin of lhs).
	 */
	template<is_point PointLhs, is_point PointRhs>
	auto dotProduct(const PointLhs& lhs, const PointRhs& rhs) -> decltype(pow<2>(std::get<2>(lhs.point())))
	{
		static_assert(is_convertible_point<PointLhs, PointRhs>, "No known conversion between types `PointLhs` and `PointRhs`.");

		// if the origins match, perform a direct comparison
		if (lhs.frameData() == rhs.frameData())
		{
			// convert both points to the nearest frame of reference which is Cartesian.
			using LCA =
			        least_common_cartesian_ancestor<typename point_traits<PointLhs>::reference_frame, typename point_traits<PointRhs>::reference_frame>::type;

			auto l = convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData());
			auto r = convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData());

			auto x0 = std::get<0>(l);
			auto y0 = std::get<1>(l);
			auto z0 = std::get<2>(l);
			auto x1 = std::get<0>(r);
			auto y1 = std::get<1>(r);
			auto z1 = std::get<2>(r);

			// dot product formula
			return x0 * x1 + y0 * y1 + z0 * z1;
		}
		// otherwise, convert to lhs frame (through an intermediary to ensure the origin is translated)
		else
		{
			using LCA =
			        least_common_cartesian_ancestor<typename point_traits<PointLhs>::reference_frame, typename point_traits<PointRhs>::reference_frame>::type;
			using Base = lowest_base_frame<typename point_traits<PointLhs>::reference_frame>::type;

			auto l             = convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData());
			auto rIntermediate = convert<typename point_traits<PointRhs>::reference_frame, Base>(rhs.point(), rhs.frameData(), rhs.frameData());
			auto r             = convert<Base, LCA>(rIntermediate, FrameData(), lhs.frameData());

			auto x0 = std::get<0>(l);
			auto y0 = std::get<1>(l);
			auto z0 = std::get<2>(l);
			auto x1 = std::get<0>(r);
			auto y1 = std::get<1>(r);
			auto z1 = std::get<2>(r);

			// dot product formula
			return x0 * x1 + y0 * y1 + z0 * z1;
		}
	}

	/**
	 * @brief		Calculates the cross product of two points
	 * @details		https://en.wikipedia.org/wiki/Cross_product
	 * @param[in]	lhs	left-hand side point.
	 * @param[in]	rhs right-hand side point.
	 * @returns		doct product of lhs and rhs.
	 */
	template<is_point PointLhs, is_point PointRhs>
	auto crossProduct(const PointLhs& lhs, const PointRhs& rhs)
	        -> std::tuple<decltype(pow<2>(std::get<2>(lhs.point()))), decltype(pow<2>(std::get<2>(lhs.point()))), decltype(pow<2>(std::get<2>(lhs.point())))>
	{
		static_assert(is_convertible_point<PointLhs, PointRhs>, "No known conversion between types `PointLhs` and `PointRhs`.");

		// convert both points to the nearest frame of reference which is Cartesian.
		using cross_product_type =
		        std::tuple<decltype(pow<2>(std::get<0>(lhs.point()))), decltype(pow<2>(std::get<1>(lhs.point()))), decltype(pow<2>(std::get<2>(lhs.point())))>;
		// if the origins match, perform a direct comparison
		if (lhs.frameData() == rhs.frameData())
		{
			using LCA =
			        least_common_cartesian_ancestor<typename point_traits<PointLhs>::reference_frame, typename point_traits<PointRhs>::reference_frame>::type;

			auto l = convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData());
			auto r = convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData());

			auto x0 = std::get<0>(l);
			auto y0 = std::get<1>(l);
			auto z0 = std::get<2>(l);
			auto x1 = std::get<0>(r);
			auto y1 = std::get<1>(r);
			auto z1 = std::get<2>(r);

			// dot product formula
			return cross_product_type(y0 * z1 - z0 * y1, z0 * x1 - x0 * z1, x0 * y1 - y0 * x1);
		}
		// otherwise, convert to ECEF
		else
		{
			using LCA = lowest_base_frame<typename point_traits<PointLhs>::reference_frame>::type;

			auto l = convert<typename point_traits<PointLhs>::reference_frame, LCA>(lhs.point(), lhs.frameData(), lhs.frameData());
			auto r = convert<typename point_traits<PointRhs>::reference_frame, LCA>(rhs.point(), rhs.frameData(), rhs.frameData());

			auto x0 = std::get<0>(l);
			auto y0 = std::get<1>(l);
			auto z0 = std::get<2>(l);
			auto x1 = std::get<0>(r);
			auto y1 = std::get<1>(r);
			auto z1 = std::get<2>(r);

			// dot product formula
			return cross_product_type(y0 * z1 - z0 * y1, z0 * x1 - x0 * z1, x0 * y1 - y0 * x1);
		}
	}

	//------------------------
	//	GEODESIC UTILITIES
	//------------------------

	/**
	 * @brief		Normalizes an angle to the range [0, 360).
	 * @param[in]	angle	Angle to normalize.
	 * @return		Normalized angle in degrees.
	 */
	inline degrees<> wrap360(degrees<> angle)
	{
		auto x = angle.to<double>();
		x      = std::fmod(x, 360.0);
		if (x < 0.0)
		{
			x += 360.0;
		}
		return units::angle::degrees<>(x);
	}

	/**
	 * @brief		Normalizes an angle to the range (-180, 180].
	 * @param[in]	angle	Angle to normalize.
	 * @return		Normalized angle in degrees.
	 */
	inline degrees<> wrap180(degrees<> angle)
	{
		auto x = angle.to<double>();
		x      = std::fmod(x, 360.0);
		if (x <= -180.0)
		{
			x += 360.0;
		}
		else if (x > 180.0)
		{
			x -= 360.0;
		}
		return units::angle::degrees<>(x);
	}

	/**
	 * @brief		Solves the inverse geodesic problem on an ellipsoid.
	 * @details		Returns the surface distance and forward azimuths using Vincenty's inverse method.
	 *				If the iterative solve fails to converge (near-antipodal cases), a spherical fallback
	 *				is used (based on the ellipsoid semi-major axis). Check usedSphericalFallback() on the result.
	 *
	 *				This function is intended for navigation and simulation use-cases; for guaranteed
	 *				convergence and nanometer-level accuracy on all pairs, consider a Karney-style method.
	 * @tparam		Datum	Datum of the input points.
	 * @tparam		EllipsoidType	Ellipsoid type (must satisfy the ellipsoid concept).
	 * @param[in]	a	First geodetic point.
	 * @param[in]	b	Second geodetic point.
	 * @return		GeodesicInverseResult containing distance, initial bearing, and final bearing.
	 */
	template<class GeodeticPoint,
	         class Datum         = typename traits::frame_traits<typename traits::point_traits<GeodeticPoint>::reference_frame>::datum_type,
	         class EllipsoidType = horizontal_datum_traits<typename datum_traits<Datum>::horizontal_datum>::reference_ellipsoid>
	    requires(traits::is_point<GeodeticPoint>)
	GeodesicInverseResult geodesicInverse(const GeodeticPoint& a, const GeodeticPoint& b)
	{
		static_assert(traits::is_datum<Datum>, "`Datum` template parameter does not satisfy the datum concept.");
		static_assert(traits::is_ellipsoid<EllipsoidType>, "`EllipsoidType` template parameter does not satisfy the ellipsoid concept.");

		using units::angle::degrees;
		using units::angle::radians;
		using units::length::meters;

		// Convert inputs to radians (typed), then immediately extract scalars for trig. The tagged
		// latitude/longitude accessors are unwrapped to plain angles here at the math boundary.
		const auto phi1_q = radians<>(a.latitude().template to<units::angle::degrees<>>());
		const auto phi2_q = radians<>(b.latitude().template to<units::angle::degrees<>>());
		const auto L_q    = radians<>(wrap180(b.longitude().template to<units::angle::degrees<>>() - a.longitude().template to<units::angle::degrees<>>()));

		const double phi1 = phi1_q.template to<double>();
		const double phi2 = phi2_q.template to<double>();
		const double L    = L_q.template to<double>();

		// Ellipsoid parameters
		const double f = EllipsoidType::f();

		// These should be in meters. If EllipsoidType::a()/b() already return meters<>,
		// `.to<double>()` is the minimal boundary-crossing needed.
		const double a_m = EllipsoidType::a().template to<double>();
		const double b_m = EllipsoidType::b().template to<double>();

		// Reduced latitudes
		const double U1 = std::atan((1.0 - f) * std::tan(phi1));
		const double U2 = std::atan((1.0 - f) * std::tan(phi2));

		const double sinU1 = std::sin(U1);
		const double cosU1 = std::cos(U1);
		const double sinU2 = std::sin(U2);
		const double cosU2 = std::cos(U2);

		// Iteration
		double lambda      = L;
		double lambda_prev = 0.0;

		double sinSigma   = 0.0;
		double cosSigma   = 0.0;
		double sigma      = 0.0;
		double sinAlpha   = 0.0;
		double cos2Alpha  = 0.0;
		double cos2SigmaM = 0.0;

		constexpr int    kMaxIters  = 200;
		constexpr double kLambdaEps = 1e-14;

		bool converged = false;

		for (int iter = 0; iter < kMaxIters; ++iter)
		{
			const double sinLambda = std::sin(lambda);
			const double cosLambda = std::cos(lambda);

			const double t1 = cosU2 * sinLambda;
			const double t2 = cosU1 * sinU2 - sinU1 * cosU2 * cosLambda;

			sinSigma = std::sqrt(t1 * t1 + t2 * t2);
			if (sinSigma == 0.0)
			{
				// coincident points
				return GeodesicInverseResult(0.0_m, 0.0_deg, 0.0_deg);
			}

			cosSigma = sinU1 * sinU2 + cosU1 * cosU2 * cosLambda;
			sigma    = std::atan2(sinSigma, cosSigma);

			sinAlpha  = (cosU1 * cosU2 * sinLambda) / sinSigma;
			cos2Alpha = 1.0 - sinAlpha * sinAlpha;

			if (cos2Alpha != 0.0)
			{
				cos2SigmaM = cosSigma - (2.0 * sinU1 * sinU2) / cos2Alpha;
			}
			else
			{
				cos2SigmaM = 0.0;    // equatorial line
			}

			const double C = (f / 16.0) * cos2Alpha * (4.0 + f * (4.0 - 3.0 * cos2Alpha));

			lambda_prev = lambda;
			lambda      = L + (1.0 - C) * f * sinAlpha * (sigma + C * sinSigma * (cos2SigmaM + C * cosSigma * (-1.0 + 2.0 * cos2SigmaM * cos2SigmaM)));

			if (std::abs(lambda - lambda_prev) < kLambdaEps)
			{
				converged = true;
				break;
			}
		}

		if (!converged)
		{
			// Spherical fallback on radius a (semi-major axis).
			const double dphi = phi2 - phi1;
			const double dlam = L;

			const double sin_dphi_2 = std::sin(dphi / 2.0);
			const double sin_dlam_2 = std::sin(dlam / 2.0);

			const double h = sin_dphi_2 * sin_dphi_2 + std::cos(phi1) * std::cos(phi2) * sin_dlam_2 * sin_dlam_2;

			// At antipodes h can round just above one.
			const double c = 2.0 * std::atan2(std::sqrt(h), std::sqrt((std::max)(0.0, 1.0 - h)));
			const double s = a_m * c;

			const double y1   = std::sin(dlam) * std::cos(phi2);
			const double x1   = std::cos(phi1) * std::sin(phi2) - std::sin(phi1) * std::cos(phi2) * std::cos(dlam);
			const double azi1 = std::atan2(y1, x1);

			const double y2   = std::sin(-dlam) * std::cos(phi1);
			const double x2   = std::cos(phi2) * std::sin(phi1) - std::sin(phi2) * std::cos(phi1) * std::cos(-dlam);
			// (x2, y2) points back to the start. Reverse it for the forward arrival bearing.
			const double azi2 = std::atan2(-y2, -x2);

			return GeodesicInverseResult(meters<>(s), wrap360(degrees<>(radians<>(azi1))), wrap360(degrees<>(radians<>(azi2))), true);
		}

		// Vincenty correction terms (dimensionless series)
		const double u2 = cos2Alpha * ((a_m * a_m - b_m * b_m) / (b_m * b_m));
		const double A  = 1.0 + (u2 / 16384.0) * (4096.0 + u2 * (-768.0 + u2 * (320.0 - 175.0 * u2)));
		const double B  = (u2 / 1024.0) * (256.0 + u2 * (-128.0 + u2 * (74.0 - 47.0 * u2)));

		const double deltaSigma =
		        B * sinSigma *
		        (cos2SigmaM + (B / 4.0) * (cosSigma * (-1.0 + 2.0 * cos2SigmaM * cos2SigmaM) -
		                                   (B / 6.0) * cos2SigmaM * (-3.0 + 4.0 * sinSigma * sinSigma) * (-3.0 + 4.0 * cos2SigmaM * cos2SigmaM)));

		const double s = b_m * A * (sigma - deltaSigma);

		// Bearings (radians -> degrees) without any nested to<double>() chains
		const double sinLambda = std::sin(lambda);
		const double cosLambda = std::cos(lambda);

		const double azi1 = std::atan2(cosU2 * sinLambda, cosU1 * sinU2 - sinU1 * cosU2 * cosLambda);
		const double azi2 = std::atan2(cosU1 * sinLambda, -sinU1 * cosU2 + cosU1 * sinU2 * cosLambda);

		const auto azi1_deg = wrap360(degrees<>(radians<>(azi1)));
		const auto azi2_deg = wrap360(degrees<>(radians<>(azi2)));

		return GeodesicInverseResult(meters<>(s), azi1_deg, azi2_deg);
	}

	/**
	 * @brief		Solves the direct geodesic problem on an ellipsoid.
	 * @details		Given a start point, initial bearing, and distance, returns the destination point and the
	 *				forward azimuth at destination.
	 * @tparam		Datum			Datum of the input point.
	 * @tparam		EllipsoidType	Ellipsoid type (defaults to the datum's reference ellipsoid).
	 * @param[in]	start			Start geodetic point.
	 * @param[in]	initialBearing	Forward azimuth at start.
	 * @param[in]	distance		Surface distance to travel along the geodesic.
	 * @return		GeodesicDirectResult containing destination point and final bearing.
	 * @throws		std::runtime_error if the direct iteration fails to converge.
	 */
	template<class GeodeticPoint,
	         class Datum         = typename traits::frame_traits<typename traits::point_traits<GeodeticPoint>::reference_frame>::datum_type,
	         class EllipsoidType = horizontal_datum_traits<typename datum_traits<Datum>::horizontal_datum>::reference_ellipsoid>
	    requires(traits::is_point<GeodeticPoint>)
	GeodesicDirectResult<GeodeticPoint> geodesicDirect(const GeodeticPoint& start, degrees<> initialBearing, meters<> distance)
	{
		static_assert(traits::is_datum<Datum>, "`Datum` template parameter does not satisfy the datum concept.");
		static_assert(traits::is_ellipsoid<EllipsoidType>, "`EllipsoidType` template parameter does not satisfy the ellipsoid concept.");

		if (distance.value() == 0)
			return GeodesicDirectResult<GeodeticPoint>(start, wrap360(initialBearing));

		// Use long double internally to reduce accumulated error for long-haul routes.
		// The public API remains double-precision via the units types.
		using fp_t = long double;

		const fp_t f   = static_cast<fp_t>(EllipsoidType::f().template to<long double>());
		const fp_t a_m = static_cast<fp_t>(EllipsoidType::a().template to<long double>());
		const fp_t b_m = static_cast<fp_t>(EllipsoidType::b().template to<long double>());

		const fp_t phi1   = units::angle::radians<>(start.latitude().template to<units::angle::degrees<>>()).to<long double>();
		const fp_t L1     = units::angle::radians<>(start.longitude().template to<units::angle::degrees<>>()).to<long double>();
		const fp_t alpha1 = units::angle::radians<>(wrap360(initialBearing)).to<long double>();

		const fp_t sinAlpha1 = std::sin(alpha1);
		const fp_t cosAlpha1 = std::cos(alpha1);

		const fp_t tanU1 = (static_cast<fp_t>(1.0) - f) * std::tan(phi1);
		const fp_t cosU1 = static_cast<fp_t>(1.0) / std::sqrt(static_cast<fp_t>(1.0) + tanU1 * tanU1);
		const fp_t sinU1 = tanU1 * cosU1;

		const fp_t sigma1    = std::atan2(tanU1, cosAlpha1);
		const fp_t sinAlpha  = cosU1 * sinAlpha1;
		const fp_t cos2Alpha = static_cast<fp_t>(1.0) - sinAlpha * sinAlpha;

		const fp_t u2 = cos2Alpha * ((a_m * a_m - b_m * b_m) / (b_m * b_m));
		const fp_t A  = static_cast<fp_t>(1.0) +
		               (u2 / static_cast<fp_t>(16384.0)) *
		                       (static_cast<fp_t>(4096.0) + u2 * (-static_cast<fp_t>(768.0) + u2 * (static_cast<fp_t>(320.0) - static_cast<fp_t>(175.0) * u2)));
		const fp_t B = (u2 / static_cast<fp_t>(1024.0)) *
		               (static_cast<fp_t>(256.0) + u2 * (-static_cast<fp_t>(128.0) + u2 * (static_cast<fp_t>(74.0) - static_cast<fp_t>(47.0) * u2)));

		fp_t sigma      = static_cast<fp_t>(distance.to<long double>()) / (b_m * A);
		fp_t residual   = 0;
		fp_t cos2SigmaM = static_cast<fp_t>(0.0);
		fp_t sinSigma   = static_cast<fp_t>(0.0);
		fp_t cosSigma   = static_cast<fp_t>(0.0);
		fp_t deltaSigma = static_cast<fp_t>(0.0);

		// Always evaluate the trigonometric terms at least once, even for a full circuit.
		constexpr fp_t tolerance = static_cast<fp_t>(1e-18L);
		for (int iter = 0; iter < 500; ++iter)
		{
			cos2SigmaM = std::cos(static_cast<fp_t>(2.0) * sigma1 + sigma);
			sinSigma   = std::sin(sigma);
			cosSigma   = std::cos(sigma);

			deltaSigma = B * sinSigma *
			             (cos2SigmaM + (B / static_cast<fp_t>(4.0)) * (cosSigma * (-static_cast<fp_t>(1.0) + static_cast<fp_t>(2.0) * cos2SigmaM * cos2SigmaM) -
			                                                           (B / static_cast<fp_t>(6.0)) * cos2SigmaM *
			                                                                   (-static_cast<fp_t>(3.0) + static_cast<fp_t>(4.0) * sinSigma * sinSigma) *
			                                                                   (-static_cast<fp_t>(3.0) + static_cast<fp_t>(4.0) * cos2SigmaM * cos2SigmaM)));

			const fp_t previous = sigma;
			sigma    = static_cast<fp_t>(distance.to<long double>()) / (b_m * A) + deltaSigma;
			residual = std::abs(sigma - previous);
			if (residual <= tolerance || !std::isfinite(sigma))
				break;
		}

		// Some platforms store long double as double. Adjacent representable values
		// can straddle the fixed point even after further iteration.
		const fp_t roundoff = 2 * std::numeric_limits<fp_t>::epsilon() * std::abs(sigma);
		if (!std::isfinite(sigma) || residual > std::max(tolerance, roundoff))
			throw std::runtime_error("Direct geodesic did not converge");

		const fp_t tmp = sinU1 * sinSigma - cosU1 * cosSigma * cosAlpha1;
		const fp_t phi2 =
		        std::atan2(sinU1 * cosSigma + cosU1 * sinSigma * cosAlpha1, (static_cast<fp_t>(1.0) - f) * std::sqrt(sinAlpha * sinAlpha + tmp * tmp));

		const fp_t lambda = std::atan2(sinSigma * sinAlpha1, cosU1 * cosSigma - sinU1 * sinSigma * cosAlpha1);

		const fp_t C = (f / static_cast<fp_t>(16.0)) * cos2Alpha * (static_cast<fp_t>(4.0) + f * (static_cast<fp_t>(4.0) - static_cast<fp_t>(3.0) * cos2Alpha));
		const fp_t L =
		        lambda -
		        (static_cast<fp_t>(1.0) - C) * f * sinAlpha *
		                (sigma + C * sinSigma * (cos2SigmaM + C * cosSigma * (-static_cast<fp_t>(1.0) + static_cast<fp_t>(2.0) * cos2SigmaM * cos2SigmaM)));

		const fp_t lon2 = L1 + L;

		const fp_t alpha2 = std::atan2(sinAlpha, -tmp);

		GeodeticPoint dst(units::angle::degrees<>(units::angle::radians<>(static_cast<double>(phi2))),
		                  units::angle::degrees<>(wrap180(units::angle::degrees<>(units::angle::radians<>(static_cast<double>(lon2))))),
		                  start.altitude().template to<units::length::meters<>>());
		dst.setFrameData(start.frameData());

		const auto azi2_deg = wrap360(units::angle::degrees<>(static_cast<double>(alpha2 * static_cast<fp_t>(180.0) / std::numbers::pi_v<fp_t>)));

		return GeodesicDirectResult<GeodeticPoint>(dst, azi2_deg);
	}

	/**
	 * @brief		Convenience wrapper returning only the geodesic distance.
	 * @tparam		Datum	Datum of the input points.
	 * @param[in]	a	First point.
	 * @param[in]	b	Second point.
	 * @return		Surface distance between points (Great Circle).
	 */
	template<class GeodeticPoint>
	    requires(traits::is_point<GeodeticPoint>)
	meters<> geodesicDistance(const GeodeticPoint& a, const GeodeticPoint& b)
	{ return geodesicInverse(a, b).distance().template to<meters<>>(); }

	/**
	 * @brief		Convenience wrapper returning the initial bearing.
	 * @tparam		Datum	Datum of the input points.
	 * @param[in]	a	First point.
	 * @param[in]	b	Second point.
	 * @return		Initial bearing at point a.
	 */
	template<class GeodeticPoint>
	    requires(traits::is_point<GeodeticPoint>)
	degrees<> initialBearing(const GeodeticPoint& a, const GeodeticPoint& b)
	{ return geodesicInverse(a, b).initialBearing().template to<degrees<>>(); }

	/**
	 * @brief		Convenience wrapper returning the final bearing.
	 * @tparam		Datum	Datum of the input points.
	 * @param[in]	a	First point.
	 * @param[in]	b	Second point.
	 * @return		Final bearing at point b.
	 */
	template<class GeodeticPoint>
	    requires(traits::is_point<GeodeticPoint>)
	degrees<> finalBearing(const GeodeticPoint& a, const GeodeticPoint& b)
	{ return geodesicInverse(a, b).finalBearing().template to<degrees<>>(); }

	//------------------------
	//	ELLIPSOID INTERSECTION
	//------------------------

	/**
	 * @brief		Intersects a ray with the reference ellipsoid.
	 * @details		The ray origin is specified as an ECEF point. The ray direction is given as an ECEF
	 *				Cartesian tuple. Its magnitude is immaterial. Zero and non-finite directions miss.
	 * @tparam		HorizontalDatum	Datum used for ellipsoid parameters.
	 * @param[in]	originECEF	Ray origin point in ECEF.
	 * @param[in]	dirECEF		Ray direction vector in ECEF.
	 * @return		Nearest strictly forward intersection and its distance from the origin in metres.
	 */
	template<class EcefPoint,
	         class HorizontalDatum = typename traits::frame_traits<typename traits::point_traits<EcefPoint>::reference_frame>::datum_type,
	         class EllipsoidType   = typename horizontal_datum_traits<HorizontalDatum>::reference_ellipsoid>
	    requires(traits::is_point<EcefPoint>)
	Intersection<HorizontalDatum> intersectEllipsoid(const EcefPoint& originECEF, const CartesianTuple& dirECEF)
	{
		static_assert(traits::is_ellipsoid<EllipsoidType>, "`EllipsoidType` template parameter does not satisfy the ellipsoid concept.");

		// Bound the components before squaring so even very small and very large directions work.
		const auto [x, y, z] = dirECEF;
		if (!std::isfinite(x.value()) || !std::isfinite(y.value()) || !std::isfinite(z.value()))
			return Intersection<HorizontalDatum>();
		const double scale = std::max({std::abs(x.value()), std::abs(y.value()), std::abs(z.value())});
		if (scale == 0.0)
			return Intersection<HorizontalDatum>();

		const auto [ox, oy, oz] = originECEF.point();
		const CartesianTuple origin(ox, oy, oz);
		const auto           direction = dirECEF / scale;

		// Map the ellipsoid to a unit sphere. An exterior or surface ray must point inward.
		const auto a        = EllipsoidType::a();
		const auto b        = EllipsoidType::b();
		const auto toSphere = [a, b](const CartesianTuple& v)
		{
			return Vector3<units::dimensionless<>>(v.x() / a, v.y() / a, v.z() / b);
		};
		const auto   o       = toSphere(origin);
		const auto   d       = toSphere(direction);
		const double radius2 = o.magnitudeSquared();
		if (radius2 >= 1.0 && o.dot(d) >= 0.0)
			return Intersection<HorizontalDatum>();

		// The component of o perpendicular to d is the chord midpoint. Working from it avoids
		// subtracting nearly equal terms in the quadratic discriminant near a tangent.
		const double d2         = d.magnitudeSquared();
		const auto   closest    = d.cross(o.cross(d)) / d2;
		const double halfChord2 = 1.0 - closest.magnitudeSquared();
		if (halfChord2 < 0.0)
			return Intersection<HorizontalDatum>();

		// From outside, take the entry. On or inside the surface, only the exit is strictly forward.
		const double         offset = std::sqrt(halfChord2 / d2);
		const auto           hit    = closest + (radius2 > 1.0 ? -offset : offset) * d;
		const CartesianTuple point(hit.x() * a, hit.y() * a, hit.z() * b);
		const auto           range = (point - origin).magnitude();
		if (!std::isfinite(range.value()) || range == 0.0_m)
			return Intersection<HorizontalDatum>();

		return Intersection<HorizontalDatum>(range, point, originECEF.frameData().date);
	}

	/**
	 * @brief		Tests whether two points have clear line-of-sight over the ellipsoid.
	 * @details		This is an ellipsoid-only test. Terrain/topography is not considered.
	 * @tparam		EcefPoint		the ECEF point type of both endpoints.
	 * @tparam		HorizontalDatum	the horizontal datum recovered from the point's frame.
	 * @tparam		EllipsoidType	the reference ellipsoid of that horizontal datum.
	 * @param[in]	observer	Observer point.
	 * @param[in]	target		Target point.
	 * @return		true if the line segment between observer and target does not intersect the ellipsoid interior.
	 */
	template<class EcefPoint,
	         class HorizontalDatum = typename traits::frame_traits<typename traits::point_traits<EcefPoint>::reference_frame>::datum_type,
	         class EllipsoidType   = typename traits::horizontal_datum_traits<HorizontalDatum>::reference_ellipsoid>
	    requires(traits::is_point<EcefPoint>)
	bool isLineOfSight(const EcefPoint& observer, const EcefPoint& target)
	{
		static_assert(traits::is_ellipsoid<EllipsoidType>, "`EllipsoidType` template parameter does not satisfy the ellipsoid concept.");

		const auto ox = std::get<0>(observer.point()).template to<double>();
		const auto oy = std::get<1>(observer.point()).template to<double>();
		const auto oz = std::get<2>(observer.point()).template to<double>();

		const auto tx = std::get<0>(target.point()).template to<double>();
		const auto ty = std::get<1>(target.point()).template to<double>();
		const auto tz = std::get<2>(target.point()).template to<double>();

		const double dx = tx - ox;
		const double dy = ty - oy;
		const double dz = tz - oz;

		const double a = EllipsoidType::a().template to<double>();
		const double b = EllipsoidType::b().template to<double>();

		const double A = (dx * dx + dy * dy) / (a * a) + (dz * dz) / (b * b);
		const double B = 2.0 * ((ox * dx + oy * dy) / (a * a) + (oz * dz) / (b * b));
		const double C = (ox * ox + oy * oy) / (a * a) + (oz * oz) / (b * b) - 1.0;

		const double disc = B * B - 4.0 * A * C;
		if (disc <= 0.0)
		{
			// No intersection or tangent only.
			return true;
		}

		const double sqrtDisc = std::sqrt(disc);
		const double t0       = (-B - sqrtDisc) / (2.0 * A);
		const double t1       = (-B + sqrtDisc) / (2.0 * A);

		// If either intersection lies strictly between 0 and 1, the segment penetrates.
		const double eps = 1e-12;
		if ((t0 > eps && t0 < 1.0 - eps) || (t1 > eps && t1 < 1.0 - eps))
		{
			return false;
		}

		// If both endpoints lie on (or extremely near) the ellipsoid surface, the segment can still
		// pass through the interior (e.g., opposite-side surface points). Detect this by testing the
		// midpoint against the implicit ellipsoid equation.
		{
			const double f0      = (ox * ox + oy * oy) / (a * a) + (oz * oz) / (b * b) - 1.0;
			const double f1      = (tx * tx + ty * ty) / (a * a) + (tz * tz) / (b * b) - 1.0;
			const double surfEps = 1e-10;
			if (std::abs(f0) <= surfEps && std::abs(f1) <= surfEps)
			{
				const double mx   = 0.5 * (ox + tx);
				const double my   = 0.5 * (oy + ty);
				const double mz   = 0.5 * (oz + tz);
				const double fmid = (mx * mx + my * my) / (a * a) + (mz * mz) / (b * b) - 1.0;
				if (fmid < -1e-10)
				{
					return false;
				}
			}
		}
		return true;
	}

	namespace algorithmDetail
	{
		// Sample from the northwest corner. A native tile may have fewer columns than rows
		// even when its latitude and longitude spans are equal.
		struct TerrainGrid
		{
			TerrainGrid(const TileMetadata& tile, degrees<> resolution)
			    : north(tile.northeastLatitude()), south(tile.southwestLatitude())
			    , west(tile.southwestLongitude()), east(tile.northeastLongitude())
			    , dy(resolution == 0.0_deg ? tile.latitudeResolution() : resolution)
			    , dx(resolution == 0.0_deg && tile.longitudeResolution() > 0.0_deg ? tile.longitudeResolution() : dy)
			{
			}

			[[nodiscard]] degrees<> latitude(int row) const { return units::max(south, north - row * dy); }
			[[nodiscard]] degrees<> longitude(int col) const { return units::min(east, west + col * dx); }

			const degrees<> north, south, west, east, dy, dx;
			const int       width = samples(west, east, dx), height = samples(south, north, dy);

		private:
			static int samples(degrees<> low, degrees<> high, degrees<> step)
			{
				if (!(step > 0.0_deg) || !std::isfinite(step.value()) || high < low)
					return 0;
				// Include an endpoint lost to subtraction or division roundoff (e.g. 0.3 / 0.1).
				const auto   roundoff = std::numeric_limits<double>::epsilon() * (abs(low) + abs(high));
				const double steps    = ((high - low + roundoff) / step).value();
				return steps < std::numeric_limits<int>::max() ? static_cast<int>(steps) + 1 : 0;
			}
		};
	}    // namespace algorithmDetail

	inline namespace topography
	{
		/**
		 * @brief		creates image of tile terrain data
		 * @details		returns a  black-and-white image of the elevations stored in the given tile. If
		 *				the resolution is different than the source data, it will be interpolated (bi-cubic).
		 *				White represents the highest elevation in the tile, black represents the lowest.
		 * @param[in]	tile		pointer to the tile to generate an image of.
		 * @param[in]	resolution	angular resolution for each pixel, in degrees. Zero selects the
		 *				tile's native spacing on each axis.
		 * @returns		2D vector of bytes, representing a monochrome image.
		 */
		inline std::vector<std::vector<int8_t>> image(const AbstractTile* tile, degrees<> resolution)
		{
			if (tile == nullptr)
			{
				return {};
			}

			const algorithmDetail::TerrainGrid grid(tile->metadata(), resolution);
			const int width = grid.width, height = grid.height;
			if (height <= 0 || width <= 0)
				return {};

			std::vector<std::vector<int>>    elevations(height);
			std::vector<std::vector<int8_t>> data(height);
			struct Extrema
			{
				int low, high;
			};
			std::vector<Extrema> ranges(height);

			// Each row owns its samples and reduction. No shared cache line on the pixel path.
			algorithmDetail::parallelRows(
			        height,
			        [&](std::size_t row)
			        {
				        const degrees lat = grid.latitude(static_cast<int>(row));
				        auto&         samples = elevations[row];
				        samples.resize(width);
				        int low = std::numeric_limits<int>::max(), high = std::numeric_limits<int>::lowest();
				        for (int col = 0; col < width; ++col)
				        {
					        const int sample = tile->elevation(lat, grid.longitude(col)).to<int>();
					        samples[col]         = sample;
					        low                  = std::min(low, sample);
					        high                 = std::max(high, sample);
				        }
				        ranges[row] = {low, high};
			        },
			        1 + 4095 / width);

			int low = ranges.front().low, high = ranges.front().high;
			for (const auto& range : ranges)
			{
				low  = std::min(low, range.low);
				high = std::max(high, range.high);
			}
			if (low == high)
				return {};

			// Preserve integer truncation and the original byte representation.
			const auto span = static_cast<std::int64_t>(high) - low;
			algorithmDetail::parallelRows(
			        height,
			        [&](std::size_t row)
			        {
				        auto& output = data[row];
				        output.resize(width);
				        for (int col = 0; col < width; ++col)
					        output[col] = static_cast<int8_t>(255 * (static_cast<std::int64_t>(elevations[row][col]) - low) / span);
			        },
			        1 + 32767 / width);

			return data;
		}

		/**
		 * @brief		latitude dependent factor for hill-shading
		 * @details
		 * @param[in]	latitude latitude to calculate factor for
		 * @returns		z-factor
		 */
		inline meters<> z_factor(const degrees<> latitude)
		{
			// See: http://webhelp.esri.com/arcgisdesktop/9.3/index.cfm?TopicName=Applying%20a%20z-factor
			if (const int val = static_cast<int>(abs(latitude.to<double>())); val >= 0 && val < 10)
				return 0.00000898_m;
			else if (val >= 10 && val < 20)
				return 0.00000912_m;
			else if (val >= 20 && val < 30)
				return 0.00000956_m;
			else if (val >= 30 && val < 40)
				return 0.00001036_m;
			else if (val >= 40 && val < 50)
				return 0.00001171_m;
			else if (val >= 50 && val < 60)
				return 0.00001395_m;
			else if (val >= 60 && val < 70)
				return 0.00001792_m;
			else if (val >= 70 && val < 80)
				return 0.00002619_m;
			else
				return 0.00005156_m;
		}

		/// ESRI hillshade over a 3x3 elevation window, with separate column and row spacing.
		/// zd and zf flank the unused center elevation.
		inline uint8_t hillshadeCell(meters<> za, meters<> zb, meters<> zc,
		                             meters<> zd, meters<> zf,
		                             meters<> zg, meters<> zh, meters<> zi,
		                             meters<> cellWidth, meters<> cellHeight, radians<> zenith_r, radians<> azimuth_r)
		{
			const dimensionless<> dz_dx((zc + 2 * zf + zi - (za + 2 * zd + zg)) / (8 * cellWidth));
			const dimensionless<> dz_dy((zg + 2 * zh + zi - (za + 2 * zb + zc)) / (8 * cellHeight));

			const dimensionless<> slope = atan(sqrt(std::pow(dz_dx, 2.0) + std::pow(dz_dy, 2.0)));
			dimensionless<>       aspect = 0.0;
			if (dz_dx != 0)
			{
				aspect = atan2(dz_dy.value(), -1.0 * dz_dx.value());
				if (aspect < 0)
					aspect = aspect + pi * 2;
			}
			else if (dz_dy > 0)
			{
				aspect = pi / 2;
			}
			else if (dz_dy < 0)
			{
				aspect = 2 * pi - pi / 2;
			}
			else
			{
				aspect = 0.0;
			}

			return static_cast<uint8_t>(abs(255.0 * ((cos(zenith_r.value()) * cos(slope.value())) +
			                                         (sin(zenith_r.value()) * sin(slope.value()) * cos(azimuth_r.value() - aspect.value())))));
		}

		inline uint8_t hillshadeCell(meters<> za, meters<> zb, meters<> zc,
		                             meters<> zd, meters<> zf,
		                             meters<> zg, meters<> zh, meters<> zi,
		                             meters<> cellSize, radians<> zenith_r, radians<> azimuth_r)
		{
			return hillshadeCell(za, zb, zc, zd, zf, zg, zh, zi, cellSize, cellSize, zenith_r, azimuth_r);
		}

		/// Zero resolution selects the tile's native angular spacing on each axis.
		inline std::vector<std::vector<uint8_t>>
		hillshade(const AbstractTile* tile, degrees<> resolution = 0.0_deg, const degrees<> sunAltitude = 45.0_deg, const degrees<> sunAzimuth = 315.0_deg)
		{
			// see: http://edndoc.esri.com/arcobjects/9.2/net/shared/geoprocessing/spatial_analyst_tools/how_hillshade_works.htm
			if (tile == nullptr)
				return {};

			const algorithmDetail::TerrainGrid grid(tile->metadata(), resolution);
			const int width = grid.width, height = grid.height;
			if (width <= 0 || height <= 0)
				return {};
			std::vector<std::vector<uint8_t>> shade(height, std::vector<uint8_t>(width));
			if (width < 3 || height < 3)
				return shade;

			const radians azimuth_r = 360.0_deg - sunAzimuth + 90.0_deg;
			const radians zenith_r  = 90.0_deg - sunAltitude;

			// Retain the nominal scale of one nautical mile per arcminute on both axes.
			const meters<> cellWidth  = 1.0_nmi * grid.dx.convert<arcminutes>().value();
			const meters<> cellHeight = 1.0_nmi * grid.dy.convert<arcminutes>().value();

#if defined(COORDINATES_ENABLE_DTED) && COORDINATES_ENABLE_DTED && (defined(__cpp_rtti) || defined(_CPPRTTI))
			// Only the built-in DTED sampler can be reused without changing a caller's
			// virtual elevation queries. Each block owns its output and reads a one-post rim.
			// Keep the row loop on small grids where block scheduling can cost more than it saves.
			constexpr int minBlockGrid = 401;
			if (width >= minBlockGrid && height >= minBlockGrid && typeid(*tile) == typeid(DTEDTile))
			{
				const auto& dted = static_cast<const DTEDTile&>(*tile);
				constexpr int blockWidth = 64, blockHeight = 32;
				const int columns = 1 + (width - 3) / blockWidth;
				const int rows = 1 + (height - 3) / blockHeight;
				algorithmDetail::parallelRows(
				        static_cast<std::size_t>(columns) * rows,
				        [&](std::size_t block)
				        {
					        const int left = 1 + static_cast<int>(block % columns) * blockWidth;
					        const int top = 1 + static_cast<int>(block / columns) * blockHeight;
					        const int n = std::min(blockWidth, width - 1 - left);
					        const int bottom = top + std::min(blockHeight, height - 1 - top);

					        meters<> samples[3][blockWidth + 2];
					        const auto read = [&](int row, meters<>* line)
					        {
						        const auto lat = grid.latitude(row);
						        for (int k = 0; k < n + 2; ++k)
							        line[k] = dted.elevation(lat, grid.longitude(left - 1 + k));
					        };
					        auto above = samples[0], middle = samples[1], below = samples[2];
					        read(top - 1, above);
					        read(top, middle);
					        for (int row = top; row < bottom; ++row)
					        {
						        read(row + 1, below);
						        for (int k = 0; k < n; ++k)
							        shade[row][left + k] = hillshadeCell(above[k], above[k + 1], above[k + 2],
							                                             middle[k], middle[k + 2],
							                                             below[k], below[k + 1], below[k + 2],
							                                             cellWidth, cellHeight, zenith_r, azimuth_r);
						        std::swap(above, middle);
						        std::swap(middle, below);
					        }
				        },
				        1);
				return shade;
			}
#endif

			// Only the interior rows have a full 3x3 neighbourhood.
			algorithmDetail::parallelRows(
			        height - 2,
			        [&](std::size_t index)
			        {
				        const auto    row = static_cast<int>(index) + 1;
				        const degrees above = grid.latitude(row - 1), lat = grid.latitude(row), below = grid.latitude(row + 1);
				        // Each grid index has one coordinate, so adjacent windows share two columns.
				        degrees left = grid.longitude(0), lon = grid.longitude(1);
				        auto    za = tile->elevation(above, left), zb = tile->elevation(above, lon);
				        auto    zg = tile->elevation(below, left), zh = tile->elevation(below, lon);
				        for (int col = 1; col < width - 1; ++col)
				        {
					        const degrees right = grid.longitude(col + 1);
					        const auto    zc = tile->elevation(above, right), zi = tile->elevation(below, right);
					        const auto    zd = tile->elevation(lat, left), zf = tile->elevation(lat, right);
					        shade[row][col] = hillshadeCell(za, zb, zc, zd, zf, zg, zh, zi, cellWidth, cellHeight, zenith_r, azimuth_r);
					        left = lon;
					        lon  = right;
					        za   = zb;
					        zb   = zc;
					        zg   = zh;
					        zh   = zi;
				        }
			        },
			        1 + 127 / width);

			return shade;
		}
	}    // namespace topography
}    // namespace coordinates

#endif    // algorithm_h
