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
//
// The per-frame named axis accessors, injected into `Coordinate` by inheritance. `Coordinate<Frame, Tuple>`
// is one body, but a caller still writes `ecef.x()`, `lla.latitude()`, `aer.azimuth()` -- member syntax, a
// different name and return type per frame. `AxisAccessors<Frame, Derived>` supplies exactly those members
// for `Frame`, reading/writing the derived coordinate's tuple through `point()`/`setPoint()`. It is a
// CRTP-lite mixin: the primary template is empty (a frame with no named axes adds nothing), and each frame
// specializes it. This keeps the accessor names -- the only genuinely per-frame code -- out of the shared
// `Coordinate` body while preserving the exact member-call surface every caller already uses.
//
//--------------------------------------------------------------------------------------------------

#ifndef axisAccessors_h
#define axisAccessors_h

//------------------------
//	INCLUDES
//------------------------

#include <concepts>
#include <tuple>

#include <units.h>

#include "algorithm.h"
#include "angles.h"
#include "frameAxes.h"
#include "frameOfReference.h"
#include "geodesicDirectResult.h"
#include "geodesicInverseResult.h"
#include "heights.h"
#include "intersection.h"
#include "latitudeConversion.h"
#include "ranges.h"
#include "verticalDatum.h"

inline namespace coordinates
{
	using namespace units;

	inline namespace traits
	{
		namespace detail
		{
			// Keep the quantity kind when one measurement feeds another. Plain units can still change scale.
			template<class T, class Kind>
			concept kind_or_unit = std::same_as<T, Kind> ||
			                       (units::UnitType<T> && std::convertible_to<T, typename Kind::unit_type>);

			// Check the frame's axis before dropping a quantity tag. Plain units convert directly to
			// the storage unit, including custom scales such as radians and feet.
			template<class Frame, class Tuple, std::size_t I>
			struct axis_input
			{
				using unit = std::tuple_element_t<I, Tuple>;
				unit value{};

				constexpr axis_input() = default;
				constexpr axis_input(std::convertible_to<unit> auto v) : value(v) {}

				template<units::KindType K>
				    requires std::same_as<K, typename frame_axes<Frame>::template component<I>>
				constexpr axis_input(K v) : value(v.template to<unit>()) {}
			};

			// Optional algorithms are defined after the point and vector types. Resolve each call
			// by argument-dependent lookup at use, with the same constraints as the free function.
#define COORDINATES_BIND_ALGORITHM(name) \
	inline constexpr auto call_##name = [](const auto&... args) -> decltype(name(args...)) { return name(args...); }

			COORDINATES_BIND_ALGORITHM(normalGravity);
			COORDINATES_BIND_ALGORITHM(gravityVector);
			COORDINATES_BIND_ALGORITHM(transportRate);
			COORDINATES_BIND_ALGORITHM(displacement);
			COORDINATES_BIND_ALGORITHM(propagate);
			COORDINATES_BIND_ALGORITHM(predictMotion);
			COORDINATES_BIND_ALGORITHM(ray);
			COORDINATES_BIND_ALGORITHM(rhumbDestination);
			COORDINATES_BIND_ALGORITHM(pointAlongTrack);
			COORDINATES_BIND_ALGORITHM(fractionAlongTrack);
			COORDINATES_BIND_ALGORITHM(projectOntoTrack);
			COORDINATES_BIND_ALGORITHM(crossTrackDistance);
			COORDINATES_BIND_ALGORITHM(alongTrackDistance);
			COORDINATES_BIND_ALGORITHM(intersection);
			COORDINATES_BIND_ALGORITHM(radialIntercept);
			COORDINATES_BIND_ALGORITHM(turnArc);
			COORDINATES_BIND_ALGORITHM(tangentialVelocity);
			COORDINATES_BIND_ALGORITHM(coriolisAcceleration);
			COORDINATES_BIND_ALGORITHM(centrifugalAcceleration);
#undef COORDINATES_BIND_ALGORITHM
		}    // namespace detail

		//	----------------------------------------------------------------------------
		//	AxisAccessors<Frame, Derived>
		//  ----------------------------------------------------------------------------
		///	@brief		The named axis accessors a coordinate in `Frame` exposes, mixed in by inheritance.
		///	@details	Empty by default; each frame specializes it to add its `x()/y()/z()`,
		///				`latitude()/longitude()/altitude()`, etc. `Derived` is the `Coordinate` that owns the
		///				tuple; accessors read `self().point()` and write `self().setPoint(...)`.
		///	@tparam		Frame	the frame of reference.
		///	@tparam		Derived	the CRTP-derived coordinate type.
		//  ----------------------------------------------------------------------------
		template<class Frame, class Derived, class Tuple>
		struct AxisAccessors
		{
		};

		//------------------------------------------------------------------------------------------------------
		//	Shared CRTP plumbing: derive an accessor mixin from AxisAccessorBase to get self()/slot<I>()/set<I>().
		//------------------------------------------------------------------------------------------------------
		template<class Derived, class Tuple>
		struct AxisAccessorBase
		{
		protected:
			/// The stored type of axis `I`, taken from the frame's `Tuple` (which is complete here, unlike the
			/// still-being-defined CRTP `Derived`) -- so an accessor returns exactly what the tuple stores,
			/// whether that is `meters<double>` or a non-default unit like `inches<double>`.
			template<std::size_t I>
			using slot_type = std::tuple_element_t<I, Tuple>;

			[[nodiscard]] constexpr const Derived& self() const { return static_cast<const Derived&>(*this); }

			template<std::size_t I>
			[[nodiscard]] constexpr slot_type<I> slot() const
			{
				return std::get<I>(self().point());
			}

			template<std::size_t I, class Value>
			constexpr void setSlot(const Value& value)
			{
				auto point         = static_cast<Derived&>(*this).point();
				std::get<I>(point) = value;
				static_cast<Derived&>(*this).setPoint(point);
			}
		};

		//------------------------------------------------------------------------------------------------------
		/// Earth-fixed and geodetic positions can supply a site for these calculations.
		template<class Derived, class Tuple>
		struct SiteAccessors : AxisAccessorBase<Derived, Tuple>
		{
			using base = AxisAccessorBase<Derived, Tuple>;

			[[nodiscard]] constexpr auto ray(degrees<> azimuth, degrees<> elevation) const
			    requires requires(const Derived& site) { detail::call_ray(site, azimuth, elevation); }
			{ return detail::call_ray(base::self(), azimuth, elevation); }

			template<detail::kind_or_unit<angles::Azimuth> A, detail::kind_or_unit<angles::Elevation> E>
			    requires (units::KindType<A> || units::KindType<E>) &&
			             requires(const Derived& site) { detail::call_ray(site, degrees<>{}, degrees<>{}); }
			[[nodiscard]] constexpr auto ray(A azimuth, E elevation) const
			{ return ray(angles::Azimuth(azimuth).to<degrees<>>(), angles::Elevation(elevation).to<degrees<>>()); }

			[[nodiscard]] constexpr auto predictMotion(const auto& from, const auto& to, const auto& model) const
			    requires requires(const Derived& site) { detail::call_predictMotion(site, from, to, model); }
			{ return detail::call_predictMotion(base::self(), from, to, model); }
		};

		//	ECEF and rigid mounts share Cartesian axes. Only ECEF supplies a site.
		//------------------------------------------------------------------------------------------------------
		template<class Base>
		struct XYZAccessors : Base
		{
			using base = Base;
			[[nodiscard]] constexpr auto x() const { return base::template slot<0>(); }
			[[nodiscard]] constexpr auto y() const { return base::template slot<1>(); }
			[[nodiscard]] constexpr auto z() const { return base::template slot<2>(); }
			constexpr void               setX(typename base::template slot_type<0> v) { base::template setSlot<0>(v); }
			constexpr void               setY(typename base::template slot_type<1> v) { base::template setSlot<1>(v); }
			constexpr void               setZ(typename base::template slot_type<2> v) { base::template setSlot<2>(v); }
		};

		template<class Parent, class Transform, class Derived, class Tuple>
		struct AxisAccessors<coordinateFrames::BodyFrame<Parent, Transform>, Derived, Tuple>
		    : XYZAccessors<AxisAccessorBase<Derived, Tuple>> {};

		template<class HorizontalDatum, class Derived, class Tuple>
		struct AxisAccessors<coordinateFrames::ECEFFrame<HorizontalDatum>, Derived, Tuple> : XYZAccessors<SiteAccessors<Derived, Tuple>>
		{
			using base = AxisAccessorBase<Derived, Tuple>;

			/// Signed change in these axes, expressed in the station's length unit.
			[[nodiscard]] constexpr auto displacement(const auto& velocity, const auto& epoch) const
			    requires requires(const Derived& site) { detail::call_displacement(site, velocity, epoch); }
			{ return detail::call_displacement(base::self(), velocity, epoch); }

			/// Return a new position at the target epoch without moving this station.
			[[nodiscard]] constexpr Derived propagated(const auto& velocity, const auto& epoch) const
			    requires requires(const Derived& site) { detail::call_propagate(site, velocity, epoch); }
			{ return detail::call_propagate(base::self(), velocity, epoch); }

			/// Update position and epoch together, only after computing the complete result.
			constexpr void propagate(const auto& velocity, const auto& epoch) &
			    requires requires(const Derived& site) { site.propagated(velocity, epoch); }
			{ static_cast<Derived&>(*this) = propagated(velocity, epoch); }

			/// Intersect a ray from this point (direction in ECEF, need not be normalized) with the datum's
			/// reference ellipsoid.
			[[nodiscard]] constexpr Intersection<HorizontalDatum> intersectRay(const CartesianTuple& directionECEF) const
			{ return intersectEllipsoid(base::self(), directionECEF); }

			/// Ellipsoid-only line-of-sight to another ECEF point (terrain not considered).
			[[nodiscard]] constexpr bool hasLineOfSightTo(const Derived& target) const
			{ return isLineOfSight(base::self(), target); }
		};

		//------------------------------------------------------------------------------------------------------
		//	Geodetic: latitude / longitude / altitude (tagged), plus the geocentric + ortho/ellipsoidal verbs.
		//------------------------------------------------------------------------------------------------------
		template<class Datum, class Derived, class Tuple>
		struct AxisAccessors<coordinateFrames::Geodetic3DFrame<Datum>, Derived, Tuple> : SiteAccessors<Derived, Tuple>
		{
		private:
			template<std::size_t I>
			using input = detail::axis_input<coordinateFrames::Geodetic3DFrame<Datum>, Tuple, I>;

		public:
			using base = AxisAccessorBase<Derived, Tuple>;

			[[nodiscard]] constexpr angles::Latitude  latitude() const { return angles::Latitude(base::template slot<0>()); }
			[[nodiscard]] constexpr angles::Latitude  geodeticLatitude() const { return angles::Latitude(base::template slot<0>()); }
			[[nodiscard]] constexpr angles::Longitude longitude() const { return angles::Longitude(base::template slot<1>()); }
			[[nodiscard]] constexpr heights::kind_for<Datum> altitude() const { return heights::kind_for<Datum>(base::template slot<2>()); }

			constexpr void setLatitude(input<0> v) { base::template setSlot<0>(v.value); }
			constexpr void setLongitude(input<1> v) { base::template setSlot<1>(v.value); }
			constexpr void setAltitude(input<2> v) { base::template setSlot<2>(v.value); }

			/// Geocentric latitude on the reference ellipsoid at this geodetic latitude. Ignores altitude.
			[[nodiscard]] angles::Geocentric geocentricLatitude() const
			{
				return convertLatitude<GeocentricLatitude, typename datum_traits<Datum>::reference_ellipsoid>(latitude());
			}

			/// This point's height above the ellipsoid (HAE), converting from the datum's vertical reference.
			[[nodiscard]] heights::Ellipsoidal toEllipsoidHeight() const
			{
				return convertToEllipsoidHeight<typename datum_traits<Datum>::vertical_datum>(
				        base::template slot<0>(), base::template slot<1>(), base::template slot<2>());
			}

			/// Height in this datum's vertical reference. An ellipsoid alone supplies no geoid correction.
			[[nodiscard]] heights::Orthometric toOrthometricHeight() const
			{
				return convertFromEllipsoidHeight<typename datum_traits<Datum>::vertical_datum>(
				        base::template slot<0>(), base::template slot<1>(), toEllipsoidHeight());
			}

			//==========================================================================================
			//	GEODESIC / TWO-POINT MEASUREMENTS (a.measureTo(b)) -- thin forwarders over the free engine.
			//==========================================================================================

			/// Inverse geodesic solution (distance + both bearings) to another geodetic point.
			[[nodiscard]] GeodesicInverseResult inverseTo(const Derived& other) const
			{ return geodesicInverse(base::self(), other); }

			/// Geodesic (great-circle surface) distance to another geodetic point.
			[[nodiscard]] ranges::Geodesic distanceTo(const Derived& other) const
			{ return ranges::Geodesic(geodesicDistance(base::self(), other)); }

			/// Uniform-named companion to `distanceTo`: the geodesic surface distance.
			[[nodiscard]] ranges::Geodesic geodesicDistanceTo(const Derived& other) const
			{ return distanceTo(other); }

			/// Initial bearing (forward azimuth) to another geodetic point, normalized to [0, 360).
			[[nodiscard]] angles::Azimuth initialBearingTo(const Derived& other) const
			{ return angles::Azimuth(initialBearing(base::self(), other)); }

			/// Final bearing at the destination point, normalized to [0, 360).
			[[nodiscard]] angles::Azimuth finalBearingTo(const Derived& other) const
			{ return angles::Azimuth(finalBearing(base::self(), other)); }

			/// The common bearing to another geodetic point (its initial bearing).
			[[nodiscard]] angles::Azimuth bearingTo(const Derived& other) const
			{ return initialBearingTo(other); }

			/// Destination point reached from this point along an initial bearing over a surface distance.
			[[nodiscard]] GeodesicDirectResult<Derived> destination(degrees<> azimuth, meters<> distance) const
			{ return geodesicDirect(base::self(), azimuth, distance); }

			template<detail::kind_or_unit<angles::Azimuth> A, detail::kind_or_unit<ranges::Geodesic> D>
			    requires (units::KindType<A> || units::KindType<D>)
			[[nodiscard]] GeodesicDirectResult<Derived> destination(A azimuth, D distance) const
			{ return destination(angles::Azimuth(azimuth).to<degrees<>>(), ranges::Geodesic(distance).to<meters<>>()); }

			/// Constant-course and geodesic routes. Navigation owns the solvers.
			[[nodiscard]] auto rhumbDistanceTo(const auto& end) const
			    requires requires(const Derived& site) { rhumbDistance(site, end); }
			{ return rhumbDistance(base::self(), end); }

			[[nodiscard]] auto rhumbBearingTo(const auto& end) const
			    requires requires(const Derived& site) { rhumbBearing(site, end); }
			{ return rhumbBearing(base::self(), end); }

			[[nodiscard]] constexpr auto rhumbDestination(const auto& bearing, const auto& length) const
			    requires requires(const Derived& site) { detail::call_rhumbDestination(site, bearing, length); }
			{ return detail::call_rhumbDestination(base::self(), bearing, length); }

			[[nodiscard]] constexpr auto pointAlongTrack(const auto& end, const auto& length) const
			    requires requires(const Derived& site) { detail::call_pointAlongTrack(site, end, length); }
			{ return detail::call_pointAlongTrack(base::self(), end, length); }

			[[nodiscard]] constexpr auto fractionAlongTrack(const auto& end, units::dimensionless<> fraction) const
			    requires requires(const Derived& site) { detail::call_fractionAlongTrack(site, end, fraction); }
			{ return detail::call_fractionAlongTrack(base::self(), end, fraction); }

			[[nodiscard]] auto projectOntoTrack(const auto& start, const auto& end) const
			    requires requires(const Derived& site) { detail::call_projectOntoTrack(site, start, end); }
			{ return detail::call_projectOntoTrack(base::self(), start, end); }

			[[nodiscard]] constexpr auto crossTrackDistance(const auto& start, const auto& end) const
			    requires requires(const Derived& site) { detail::call_crossTrackDistance(site, start, end); }
			{ return detail::call_crossTrackDistance(base::self(), start, end); }

			[[nodiscard]] constexpr auto alongTrackDistance(const auto& start, const auto& end) const
			    requires requires(const Derived& site) { detail::call_alongTrackDistance(site, start, end); }
			{ return detail::call_alongTrackDistance(base::self(), start, end); }

			[[nodiscard]] constexpr auto intersection(const auto& course, const auto& other, const auto& otherCourse) const
			    requires requires(const Derived& site) { detail::call_intersection(site, course, other, otherCourse); }
			{ return detail::call_intersection(base::self(), course, other, otherCourse); }

			[[nodiscard]] constexpr auto radialIntercept(const auto& bearing, const auto& start, const auto& end) const
			    requires requires(const Derived& site) { detail::call_radialIntercept(site, bearing, start, end); }
			{ return detail::call_radialIntercept(base::self(), bearing, start, end); }

			[[nodiscard]] constexpr auto turnArc(const auto& fix, const auto& end, const auto& radius) const
			    requires requires(const Derived& site) { detail::call_turnArc(site, fix, end, radius); }
			{ return detail::call_turnArc(base::self(), fix, end, radius); }

			[[nodiscard]] constexpr auto transportRate(const auto& velocity) const
			    requires requires(const Derived& site) { detail::call_transportRate(site, velocity); }
			{ return detail::call_transportRate(base::self(), velocity); }

			[[nodiscard]] constexpr auto normalGravity() const
			    requires requires(const Derived& site) { detail::call_normalGravity(site); }
			{ return detail::call_normalGravity(base::self()); }

			[[nodiscard]] constexpr auto gravityVector(const auto&... model) const
			    requires requires(const Derived& site) { detail::call_gravityVector(site, model...); }
			{ return detail::call_gravityVector(base::self(), model...); }

			/// Straight-line (Euclidean) distance from this point to any other point.
			template<traits::is_point Point>
			[[nodiscard]] ranges::Euclidean euclideanDistanceTo(const Point& other) const
			{ return ranges::Euclidean(distance(base::self(), other)); }

			/// Slant range to a target: a straight-line distance through 3-space, so a `ranges::Euclidean`.
			template<traits::is_point Point>
			[[nodiscard]] ranges::Euclidean slantRangeTo(const Point& other) const
			{ return euclideanDistanceTo(other); }
		};

		//------------------------------------------------------------------------------------------------------
		//	ENU: east / north / up (raw lengths).
		//------------------------------------------------------------------------------------------------------
		template<class HorizontalDatum, class Derived, class Tuple>
		struct AxisAccessors<coordinateFrames::ENUFrame<HorizontalDatum>, Derived, Tuple> : AxisAccessorBase<Derived, Tuple>
		{
			using base = AxisAccessorBase<Derived, Tuple>;
			[[nodiscard]] constexpr auto east() const { return base::template slot<0>(); }
			[[nodiscard]] constexpr auto north() const { return base::template slot<1>(); }
			[[nodiscard]] constexpr auto up() const { return base::template slot<2>(); }
			constexpr void               setEast(typename base::template slot_type<0> v) { base::template setSlot<0>(v); }
			constexpr void               setNorth(typename base::template slot_type<1> v) { base::template setSlot<1>(v); }
			constexpr void               setUp(typename base::template slot_type<2> v) { base::template setSlot<2>(v); }
		};

		//------------------------------------------------------------------------------------------------------
		//	NED: north / east / down (raw lengths).
		//------------------------------------------------------------------------------------------------------
		template<class HorizontalDatum, class Derived, class Tuple>
		struct AxisAccessors<coordinateFrames::NEDFrame<HorizontalDatum>, Derived, Tuple> : AxisAccessorBase<Derived, Tuple>
		{
			using base = AxisAccessorBase<Derived, Tuple>;
			[[nodiscard]] constexpr auto north() const { return base::template slot<0>(); }
			[[nodiscard]] constexpr auto east() const { return base::template slot<1>(); }
			[[nodiscard]] constexpr auto down() const { return base::template slot<2>(); }
			constexpr void               setNorth(typename base::template slot_type<0> v) { base::template setSlot<0>(v); }
			constexpr void               setEast(typename base::template slot_type<1> v) { base::template setSlot<1>(v); }
			constexpr void               setDown(typename base::template slot_type<2> v) { base::template setSlot<2>(v); }
		};

		//------------------------------------------------------------------------------------------------------
		//	AER: azimuth / elevation / range (tagged).
		//------------------------------------------------------------------------------------------------------
		template<class HorizontalDatum, class Derived, class Tuple>
		struct AxisAccessors<coordinateFrames::AERFrame<HorizontalDatum>, Derived, Tuple> : AxisAccessorBase<Derived, Tuple>
		{
		private:
			template<std::size_t I>
			using input = detail::axis_input<coordinateFrames::AERFrame<HorizontalDatum>, Tuple, I>;

		public:
			using base = AxisAccessorBase<Derived, Tuple>;
			[[nodiscard]] constexpr angles::Azimuth   azimuth() const { return angles::Azimuth(base::template slot<0>()); }
			[[nodiscard]] constexpr angles::Elevation elevation() const { return angles::Elevation(base::template slot<1>()); }
			[[nodiscard]] constexpr ranges::Euclidean range() const { return ranges::Euclidean(base::template slot<2>()); }
			constexpr void setAzimuth(input<0> v) { base::template setSlot<0>(v.value); }
			constexpr void setElevation(input<1> v) { base::template setSlot<1>(v.value); }
			constexpr void setRange(input<2> v) { base::template setSlot<2>(v.value); }

			/// Look angles (azimuth, elevation, range) of a target as seen from an observer. Azimuth/elevation/
			/// range are inherently observer-relative, so this makes the observer explicit: it builds the AER
			/// coordinate of `target` in the local frame whose origin is `observer`, running the full
			/// conversion pipeline (through ECEF, honoring datums).
			template<class ObserverPoint, class TargetPoint>
			    requires(traits::is_point<ObserverPoint> && traits::is_point<TargetPoint>)
			[[nodiscard]] static Derived fromObserver(const ObserverPoint& observer, const TargetPoint& target)
			{
				const typename Derived::local_origin_type origin(observer);
				return Derived(target, origin, origin.date());
			}
		};
	}    // namespace traits
}    // namespace coordinates

#endif    // axisAccessors_h
