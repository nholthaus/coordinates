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
// Kinematic state primitives: frame-tagged velocity, acceleration, and angular-rate vectors, plus the
// rotating-frame quantities that relate them across frames (the Earth rate omega_ie, the transport rate
// omega_en, and the Coriolis/centrifugal contribution terms). These are the STATE an external integrator
// reads and writes; this library supplies the typed vectors and the correct transforms, not the integrator
// or the time loop. Each type is a `Vector<Frame, Unit>` with the appropriate `units` quantity, so it
// inherits the frame tag, the rotation-only frame conversion, the algebra, and the opt-in Eigen interop.
//
//--------------------------------------------------------------------------------------------------

#ifndef kinematics_h
#define kinematics_h

//------------------------
//	INCLUDES
//------------------------

#include <cmath>
#include <limits>
#include <stdexcept>
#include <units.h>

#include "frameOfReference.h"
#include "vector.h"

inline namespace coordinates
{
	//======================================================
	//	KINEMATIC VECTOR TYPES (frame-tagged, unit-typed)
	//======================================================

	// The kinematic-state vectors are named `...Vector` to read as state and to avoid colliding with the
	// `units` dimension concepts (`units::Velocity`, `units::Acceleration`, `units::AngularVelocity`), which
	// are pulled into this namespace by the `using namespace units` in sibling headers.

	/// A velocity expressed in `Frame` (components in meters per second).
	template<class Frame>
	using VelocityVector = Vector<Frame, units::velocity::meters_per_second<>>;

	/// An acceleration expressed in `Frame` (components in meters per second squared).
	template<class Frame>
	using AccelerationVector = Vector<Frame, units::acceleration::meters_per_second_squared<>>;

	/// An angular rate expressed in `Frame` (components in radians per second). Used for body rates and for
	/// the Earth rate `omega_ie` and transport rate `omega_en`.
	template<class Frame>
	using AngularRateVector = Vector<Frame, units::angular_velocity::radians_per_second<>>;

	namespace motion_detail
	{
		// Form the change before adding it to a possibly Earth-sized position. Keep the
		// position's component unit and starting frame data even for a different velocity scale.
		template<class P, class Frame, class Unit, units::Time Duration>
		    requires std::same_as<Frame, typename P::reference_frame> && units::same_dimension<Unit, units::velocity::meters_per_second<>>
		[[nodiscard]] constexpr auto linearDisplacement(const P& start, const Vector<Frame, Unit>& velocity, Duration dt)
		{
			using Length = std::tuple_element_t<0, typename P::tuple_type>;
			// Read the stored axes directly. With a temporary vector() tuple, MSVC 19.52 /O2
			// can repeat the X displacement on Y for asymmetric velocities.
			const auto& v = velocity.components();
			Vector<Frame, Length> delta(v.x() * dt, v.y() * dt, v.z() * dt);
			delta.setFrameData(start.frameData());
			return delta;
		}
	}    // namespace motion_detail

	//======================================================
	//	EARTH ROTATION
	//======================================================

	namespace earth
	{
		/// Earth's nominal inertial rotation rate (WGS84), 7.292115e-5 rad/s.
		inline constexpr units::angular_velocity::radians_per_second<> ROTATION_RATE{7.2921150e-5};

		//------------------------------------------------------------------------------------------------------
		//	FUNCTION: angularVelocity [free]
		//------------------------------------------------------------------------------------------------------
		/// @brief		Earth's angular-velocity vector omega_ie, expressed in ECEF (and, by conversion, ECI).
		/// @details	Earth rotates about the Z axis of the Earth-fixed / inertial frames, so omega_ie is a
		///				pure +Z angular rate of magnitude `ROTATION_RATE`. Returned as an `AngularRate` in the
		///				ECEF frame of the requested horizontal datum; convert it to any other frame with the
		///				normal (rotation-only) vector conversion.
		/// @tparam		HorizontalDatum	the horizontal datum keying the ECEF frame.
		/// @return		omega_ie as an ECEF-frame `AngularRateVector`.
		//------------------------------------------------------------------------------------------------------
		template<class HorizontalDatum>
		[[nodiscard]] constexpr AngularRateVector<coordinateFrames::ECEFFrame<HorizontalDatum>> angularVelocity()
		{
			using RadPerSec = units::angular_velocity::radians_per_second<>;
			return AngularRateVector<coordinateFrames::ECEFFrame<HorizontalDatum>>(RadPerSec(0.0), RadPerSec(0.0), ROTATION_RATE);
		}
	}    // namespace earth

	//======================================================
	//	ROTATING-FRAME RATE TERMS
	//======================================================
	//	The additive pieces an external integrator sums to relate rates and accelerations across the rotating
	//	Earth. This library provides the terms; it does NOT integrate them.

	//------------------------------------------------------------------------------------------------------
	//	FUNCTION: transportRate [free]
	//------------------------------------------------------------------------------------------------------
	/// @brief		The transport rate omega_en: the angular rate of the local NED frame with respect to the
	///				Earth-fixed frame, produced by moving over the curved ellipsoid.
	/// @details	In NED, `omega_en = [ vE/(N+h), -vN/(M+h), -vE*tan(phi)/(N+h) ]`, where `M` and `N` are the
	///				meridian and prime-vertical radii of curvature of the datum's ellipsoid at the geodetic
	///				latitude, `h` the height above the ellipsoid, and `(vN, vE)` the north/east ground-velocity
	///				components. The NED origin retains the height in the position's datum and its observation date.
	/// @throws		std::invalid_argument if the velocity lacks an origin or its local axes or date differ.
	/// @throws		std::domain_error at either pole for nonzero east velocity. The meridional limit
	///				uses the longitude specified by the caller.
	/// @tparam		GeodeticPoint	a geodetic point type (carries latitude, height, and its datum).
	/// @param[in]	position	the geodetic position (supplies latitude, height, and the ellipsoid).
	/// @param[in]	velocityNED	the ground velocity expressed in the NED axes at `position`.
	/// @return		omega_en as an NED-frame `AngularRateVector`.
	//------------------------------------------------------------------------------------------------------
	template<traits::is_point GeodeticPoint>
	    requires std::same_as<typename GeodeticPoint::reference_frame, Geodetic3DFrame<typename GeodeticPoint::reference_frame::datum_type>>
	[[nodiscard]] auto transportRate(const GeodeticPoint& position,
	                                 const VelocityVector<coordinateFrames::NEDFrame<typename traits::point_traits<GeodeticPoint>::reference_frame::datum_type>>& velocityNED)
	{
		using Datum      = typename traits::point_traits<GeodeticPoint>::reference_frame::datum_type;
		using Ellipsoid  = typename traits::horizontal_datum_traits<typename traits::datum_traits<Datum>::horizontal_datum>::reference_ellipsoid;
		using RadPerSec  = units::angular_velocity::radians_per_second<>;
		using meters     = units::length::meters<>;

		const PositionGeodetic<Datum> origin(dispatchers::sphericalComponents(position.point()), position.frameData().date);
		if (!velocityNED.hasOrigin())
			throw std::invalid_argument("Transport rate requires a velocity anchored to the site");
		const auto frame = velocityNED.frameData();
		if (frame.date != origin.date())
			throw std::invalid_argument("Transport rate requires matching observation dates");

		// Height changes curvature, but the local axes depend only on latitude and longitude.
		// Allow for unit conversion roundoff and equivalent longitudes, including at the poles.
		constexpr double tolerance = 4 * std::numeric_limits<double>::epsilon() * 180;
		const double dLat = std::get<0>(frame.origin).raw() - origin.latitude().raw();
		const double dLon = std::remainder(std::get<1>(frame.origin).raw() - origin.longitude().raw(), 360.0);
		if (!(std::abs(dLat) <= tolerance && std::abs(dLon) <= tolerance))
			throw std::invalid_argument("Transport rate requires velocity in the site's north, east and down axes");

		const double phi = origin.latitude().template to<units::angle::radians<>>().value();
		const meters h   = origin.toEllipsoidHeight().template to<meters>();

		const double a  = Ellipsoid::a().value();
		const double e2 = Ellipsoid::e2();
		const double s  = std::sin(phi);
		const double w  = std::sqrt(1.0 - e2 * s * s);
		const meters N(a / w);                              // prime-vertical radius of curvature
		const meters M(a * (1.0 - e2) / (w * w * w));       // meridian radius of curvature

		const double vN = std::get<0>(velocityNED.vector()).value();
		const double vE = std::get<1>(velocityNED.vector()).value();

		// An eastward track needs a longitude rate. At the pole no finite rate can supply it.
		if (vE != 0 && std::abs(origin.latitude().raw()) == 90)
			throw std::domain_error("Eastward transport rate is undefined at a pole");

		const double Nh = (N + h).value();
		const double Mh = (M + h).value();

		return AngularRateVector<coordinateFrames::NEDFrame<Datum>>(
		        RadPerSec(vE / Nh),
		        RadPerSec(-vN / Mh),
		        RadPerSec(vE == 0 ? 0 : -vE * std::tan(phi) / Nh),
		        origin,
		        origin.date());
	}

	namespace kinematicsDetail
	{
		// Cancel one radian per differentiation after checking the local frame.
		template<class Result, class Frame, class Unit>
		[[nodiscard]] constexpr Result rotationTerm(const AngularRateVector<Frame>& omega, const Vector<Frame, Unit>& value)
		{
			const auto [x, y, z] = omega.cross(value).vector();
			constexpr units::angle::radians<> radian(1.0);
			Result result(x / radian, y / radian, z / radian);
			result.setFrameData(value.frameData());
			return result;
		}
	}    // namespace kinematicsDetail

	/// @brief Velocity omega x r of a point fixed to a rotating frame, relative to its origin.
	/// @param[in] omega Angular velocity of the moving frame relative to the observer.
	/// @param[in] offset Displacement from the rotation origin, expressed in the same axes.
	template<class Frame, class Unit>
	    requires units::same_dimension<Unit, units::length::meters<>>
	[[nodiscard]] constexpr VelocityVector<Frame> tangentialVelocity(const AngularRateVector<Frame>& omega, const Vector<Frame, Unit>& offset)
	{
		return kinematicsDetail::rotationTerm<VelocityVector<Frame>>(omega, offset);
	}

	/// @brief The positive transport term 2 omega x v added when expressing acceleration in the parent frame.
	/// @details Subtract this term for the apparent acceleration seen by a rotating observer.
	/// @param[in] omega Angular velocity of the rotating frame relative to its parent.
	/// @param[in] velocity Velocity relative to the rotating frame, in the same axes as omega.
	template<class Frame>
	[[nodiscard]] constexpr AccelerationVector<Frame> coriolisAcceleration(const AngularRateVector<Frame>& omega, const VelocityVector<Frame>& velocity)
	{
		return kinematicsDetail::rotationTerm<AccelerationVector<Frame>>(omega, velocity) * units::dimensionless<>(2.0);
	}

	/// @brief Outward apparent acceleration -omega x (omega x r) in the rotating frame.
	/// @details A point fixed to the rotating frame has the opposite (inward) centripetal
	///          acceleration in a stationary frame when the rate is constant and the origin is fixed.
	/// @param[in] omega Angular velocity of the rotating frame relative to its parent.
	/// @param[in] offset Displacement from the rotation origin, expressed in the same axes.
	template<class Frame, class Unit>
	    requires units::same_dimension<Unit, units::length::meters<>>
	[[nodiscard]] constexpr AccelerationVector<Frame> centrifugalAcceleration(const AngularRateVector<Frame>& omega, const Vector<Frame, Unit>& offset)
	{
		const auto velocity = tangentialVelocity(omega, offset);
		return kinematicsDetail::rotationTerm<AccelerationVector<Frame>>(omega, velocity) * units::dimensionless<>(-1.0);
	}
}    // namespace coordinates

#endif    // kinematics_h
