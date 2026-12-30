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

#ifndef coordinates_inertial_h
#define coordinates_inertial_h

#include <numbers>
#include <stdexcept>

#include "kinematics.h"
#include "rotation.h"

inline namespace coordinates
{
	namespace earth
	{
		/// IAU 2000 Earth rotation angle in [0, 2 pi), using UT1 days since JD 2451545.0.
		/// Keep fractional days separate from the slowly varying term.
		/// Reference: IERS Conventions (2010), chapter 5, equation 5.15.
		[[nodiscard]] constexpr units::angle::radians<> rotationAngle(units::time::days<> ut1SinceJ2000)
		{
			const double days = ut1SinceJ2000.raw();
			// Keep truncation defined even for invalid floating point inputs.
			if (!(days > -0x1p52 && days < 0x1p52))
				throw std::domain_error("Expected finite UT1 days relative to J2000 with sub-day resolution");
			const double fraction = days - static_cast<long long>(days);
			const double turns    = 0.7790572732640 + fraction + 0.00273781191135448 * days;
			const double part     = turns - static_cast<long long>(turns);
			const double positive = part < 0.0 ? part + 1.0 : part;
			return units::angle::radians<>((positive < 1.0 ? positive : 0.0) * (2.0 * std::numbers::pi));
		}
	}    // namespace earth

	/// The orientation at one supplied instant. Reuse the same rotation across a batch.
	/// UT1 and the observation year used by datum transformations are independent.
	class EarthRotation
	{
	public:
		explicit constexpr EarthRotation(units::time::days<> ut1SinceJ2000)
		    : m_rotation(rotation::toQuaternion(rotation::EulerAngles(earth::rotationAngle(ut1SinceJ2000), degrees<>(0), degrees<>(0))))
		{
		}

		[[nodiscard]] constexpr const rotation::Quaternion& fixedToInertial() const noexcept { return m_rotation; }

	private:
		rotation::Quaternion m_rotation;
	};

	inline namespace coordinateFrames
	{
		/// Geocentric, spin-only inertial axes. ECEF +X turns east by ERA about the common north pole.
		/// Ignores polar motion, precession and nutation. The caller supplies UT1.
		template<class HorizontalDatum>
		struct ECIFrame : frameOfReference<HorizontalDatum, ECEFFrame<HorizontalDatum>, CartesianTuple>
		{
			using conversion_data = EarthRotation;

			[[nodiscard]] static constexpr CartesianTuple convertToBaseFrame(const CartesianTuple& p, const EarthRotation& epoch)
			{
				return epoch.fixedToInertial().conjugate().rotate(p);
			}

			[[nodiscard]] static constexpr CartesianTuple convertFromBaseFrame(const CartesianTuple& p, const EarthRotation& epoch)
			{
				return epoch.fixedToInertial().rotate(p);
			}

			/// Nominal WGS84 Earth rate. The inertial and Earth-fixed Z axes coincide in this model.
			[[nodiscard]] static constexpr AngularRateVector<ECIFrame> angularVelocity()
			{
				return AngularRateVector<ECIFrame>(earth::angularVelocity<HorizontalDatum>().components());
			}
		};
	}    // namespace coordinateFrames
}    // namespace coordinates

#endif    // coordinates_inertial_h
