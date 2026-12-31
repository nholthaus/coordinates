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

#ifndef framesOfReference_h__
#define framesOfReference_h__

//------------------------
//	INCLUDES
//------------------------

#include <limits>
#include <tuple>
#include <type_traits>
#include <units.h>
#include <utility>

#include "angles.h"
#include "coordinate_traits.h"
#include "datum.h"
#include "heights.h"
#include "horizontalDatum.h"
#include "ranges.h"
#include "rotationDetail.h"
#include "vector3.h"

inline namespace coordinates
{
	using namespace units;

	//----------------------------------
	//	BASE FRAME TYPE
	//----------------------------------

	/**
	 * @brief		base Frame class
	 * @details		Frame types may be derived from this class, but need not be. A frame class must
	 *				define the `frame_category` and `base_frame_type` typedefs.
	 * @note		inheritance from `frame` class is not sufficient to satisfy the frame concept, because
	 *				the static functions `convertToBaseFrame` and `convertFromBaseFrame` are also required,
	 *				and static functions cannot be virtual.
	 */
	template<class Datum, class Base, class Tuple>
	struct frameOfReference
	{
		using datum_type      = Datum;
		using base_frame_type = Base;
		using tuple_type      = Tuple;    // tuple type that the frame can conver from
	};

	//----------------------------------
	//	TYPEDEFS
	//----------------------------------

	// `CartesianTuple` (a `Vector3<meters<>>`) and `CartesianVector` come from vector3.h. The spherical and
	// orientation tuples remain plain `std::tuple` -- they are heterogeneous (angle, angle, length), not vectors.
	using SphericalTuple   = std::tuple<degrees<>, degrees<>, meters<>>;
	using OrientationTuple = std::tuple<degrees<>, degrees<>, degrees<>>;

	inline namespace traits
	{
		namespace detail
		{
			// The storage tuple is shared by geodetic and look angles. Name the axes at
			// the frame edge, and require those same kinds when packing the result.
			template<class First, class Second, class Length>
			struct spherical_axes
			{
				using components = std::tuple<First, Second, Length>;

				[[nodiscard]] static constexpr SphericalTuple point(First first, Second second, Length length)
				{
					return {first.template to<degrees<>>(), second.template to<degrees<>>(), length.template to<meters<>>()};
				}
			};
		}
	}

	constexpr auto NULL_POINT       = CartesianTuple(0.0_m, 0.0_m, 0.0_m);
	constexpr auto NULL_ORIGIN      = SphericalTuple(0.0_deg, 0.0_deg, 0.0_m);
	constexpr auto NULL_ORIENTATION = OrientationTuple(0.0_deg, 0.0_deg, 0.0_deg);

	/**
	 * @brief		Frame metadata
	 * @details		Some frames of reference have time-varying definitions, such as
	 *				vehicle carried NED, or body-axis frames. `frameData` contains the
	 *				additional metadata required to perform such conversions.
	 * @note		when subclassing, it's advisable to create constructors for each valid permutation
	 *				of required data for a single conversion. This way, the point can call the convert
	 *				function with just the data required,
	 */
	struct FrameData
	{
		constexpr FrameData()
		    : origin(0.0_deg, 0.0_deg, 0.0_m)
		    , orientation(0.0_deg, 0.0_deg, 0.0_deg)
		    , date(0) {};

		constexpr FrameData(SphericalTuple origin)
		    : origin(std::move(origin))
		    , orientation(0.0_deg, 0.0_deg, 0.0_deg)
		    , date(0) {};

		constexpr FrameData(OrientationTuple orientation)
		    : origin(0.0_deg, 0.0_deg, 0.0_m)
		    , orientation(std::move(orientation))
		    , date(0) {};

		constexpr FrameData(years<> date)
		    : origin(0.0_deg, 0.0_deg, 0.0_m)
		    , orientation(0.0_deg, 0.0_deg, 0.0_deg)
		    , date(date) {};

		constexpr FrameData(SphericalTuple origin, OrientationTuple orientation)
		    : origin(std::move(origin))
		    , orientation(std::move(orientation))
		    , date(0) {};

		constexpr FrameData(SphericalTuple origin, years<> date)
		    : origin(std::move(origin))
		    , orientation(0.0_deg, 0.0_deg, 0.0_deg)
		    , date(date) {};

		constexpr FrameData(const SphericalTuple& origin, const OrientationTuple& orientation, years<> date)
		    : origin(origin)
		    , orientation(orientation)
		    , date(date) {};

		// Accept any (angle, angle, length) tuple origin and normalize to canonical units.
		template<typename Angle0, typename Angle1, typename Length>
		    requires(units::traits::is_angle_unit_v<std::remove_cvref_t<Angle0>> && units::traits::is_angle_unit_v<std::remove_cvref_t<Angle1>> &&
		             units::traits::is_length_unit_v<std::remove_cvref_t<Length>>)
		constexpr FrameData(const std::tuple<Angle0, Angle1, Length>& originIn)
		    : origin(std::get<0>(originIn), std::get<1>(originIn), std::get<2>(originIn))
		    , orientation(0.0_deg, 0.0_deg, 0.0_deg)
		    , date(0){};

		SphericalTuple   origin;         ///< Origin of the frame, with respect to the base frame.
		OrientationTuple orientation;    ///< Orientation of the frame, with respect to the base frame.
		years<>          date;           ///< Date of observation.
	};

	constexpr bool operator==(const FrameData& lhs, const FrameData& rhs)
	{ return (lhs.origin == rhs.origin && lhs.orientation == rhs.orientation && lhs.date == rhs.date); }

	constexpr bool operator!=(const FrameData& lhs, const FrameData& rhs)
	{ return !(lhs == rhs); }

	inline std::ostream& operator<<(std::ostream& os, const FrameData& f)
	{
		os << "{ (";
		os << std::get<0>(f.origin) << ",";
		os << std::get<1>(f.origin) << ",";
		os << std::get<2>(f.origin);
		os << ") , (";
		os << std::get<0>(f.orientation) << ",";
		os << std::get<1>(f.orientation) << ",";
		os << std::get<2>(f.orientation);
		os << ") , ";
		os << f.date;
		os << " }";
		return os;
	}

	//----------------------------------
	//	ASSERT HELPER
	//----------------------------------

	constexpr void requireSameFrameData(const FrameData& lhs, const FrameData& rhs, const char* message)
	{
		if (!(lhs == rhs))
			throw std::logic_error(message);
	}

	//----------------------------------
	//	COORDINATE FRAMES OF REFERENCE
	//----------------------------------

	// The horizontal datum an ECEF frame is keyed on, whether `Datum` is a full 3-D datum (take its
	// horizontal component) or already a horizontal-only datum (use it directly). An ECEF vector is a purely
	// horizontal-datum quantity, so it accepts either and reduces to the horizontal datum. A full datum also
	// satisfies `is_horizontal_datum`, so the full-datum case is discriminated by `is_datum` (which a
	// horizontal-only datum does NOT satisfy), and the primary template is the horizontal-only identity.
	template<class Datum>
	struct ecef_horizontal_datum
	{
		using type = Datum;
	};
	template<class Datum>
	    requires(coordinates::traits::is_datum<Datum>)
	struct ecef_horizontal_datum<Datum>
	{
		using type = typename datum_traits<Datum>::horizontal_datum;
	};
	template<class Datum>
	using ecef_horizontal_datum_t = typename ecef_horizontal_datum<Datum>::type;

	// Preserve the unit types at the frame boundary. The rotation primitives select
	// the C++23 constant-evaluation fallback or the standard library at runtime.
	namespace frame_math
	{
		constexpr dimensionless<> sin(radians<> angle) noexcept
		{
			return rotation::detail::sinDouble(angle.raw());
		}

		constexpr dimensionless<> cos(radians<> angle) noexcept
		{
			return rotation::detail::cosDouble(angle.raw());
		}

		constexpr radians<> atan2(meters<> y, meters<> x) noexcept
		{
			return radians<>(rotation::detail::atan2Double(y.raw(), x.raw()));
		}

		template<class Quantity>
		constexpr Quantity abs(Quantity value) noexcept
		{
			if consteval
			{
				return value.raw() < 0 ? -value : value;
			}
			else
			{
				return units::abs(value);
			}
		}

		constexpr meters<> hypot(meters<> x, meters<> y) noexcept
		{
			if consteval
			{
				// Scale before squaring so a very short or very long range stays representable.
				const auto a  = frame_math::abs(x);
				const auto b  = frame_math::abs(y);
				const auto hi = a < b ? b : a;
				if (hi.raw() == 0) return 0_m;
				const auto t = (a < b ? a : b) / hi;
				return hi * sqrt(1.0 + t * t);
			}
			else
			{
				return units::hypot(x, y);
			}
		}
	}

	inline namespace coordinateFrames
	{
		/**
		 * @brief		Earth-centered, Earth-fixed frame of reference
		 * @details		https://en.wikipedia.org/wiki/ECEF
		 *				ECEF ("Earth-Centered, Earth-Fixed"), also known as ECR ("Earth Centered Rotational"),
		 *				is a geographic coordinate system and Cartesian coordinate system, and is
		 *				sometimes known as a "conventional terrestrial" system. It represents positions
		 *				as an X, Y, and Z coordinate. The point (0,0,0) is defined as the center of
		 *				mass of the Earth, hence the name Earth-Centered. Its axes are aligned with
		 *				the International Reference Pole (IRP) and International Reference Meridian
		 *				(IRM) that are fixed with respect to the surface of the Earth, hence the name
		 *				Earth-Fixed. This term can cause confusion since the Earth does not rotate
		 *				about the z-axis (unlike an inertial system such as ECI), and is therefore
		 *				alternatively called ECR.\n\n
		 *				The z-axis is pointing towards the north but it does not coincide exactly with
		 *				the instantaneous Earth rotational axis. The slight "wobbling" of the rotational
		 *				axis is known as polar motion. The x-axis intersects the sphere of the Earth
		 *				at 0� latitude (Equator) and 0� longitude (Greenwich). This means that ECEF
		 *				rotates with the earth and therefore, coordinates of a point fixed on the
		 *				surface of the earth do not change. Conversion from a WGS84 Datum to ECEF
		 *				can be used as an intermediate step in converting velocities to the North
		 *				East Down coordinate system.
		 * @tparam		HorizontalDatum	2-dimensional horizontal datum the ECEF frame is based on
		 */
		template<class HorizontalDatum>
		struct ECEFFrame : frameOfReference<HorizontalDatum, ECEFFrame<typename horizontal_datum_traits<HorizontalDatum>::reference_frame>, CartesianTuple>
		{
			using tuple_type      = frameOfReference<HorizontalDatum,
			                                         ECEFFrame<typename horizontal_datum_traits<HorizontalDatum>::reference_frame>,
			                                         CartesianTuple>::tuple_type;
			using base_tuple_type = frameOfReference<HorizontalDatum,
			                                         ECEFFrame<typename horizontal_datum_traits<HorizontalDatum>::reference_frame>,
			                                         CartesianTuple>::base_frame_type::tuple_type;

			/**
			 * @brief		convert ellipsoidal ecef frame to an ITRF frame.
			 * @details		Uses a time-dependent 14-parameter helmert transform for the conversion.
			 * @tparam		Args	arguments not used by this conversion, but which may be passed
			 *						down from the conversion dispatcher.
			 * @param[in]	p		position vector in ECEF coordinates
			 * @param[in]	f		additional metadata about the frame of reference for the conversion.
			 * @returns		position vector in ITRF coordinates
			 */
			template<class... Args>
			static constexpr base_tuple_type convertToBaseFrame(const tuple_type& p, const FrameData& f, Args...)
			{
				if (f.date != 0_yr)
				{
					return inversePositionVectorTransform<HorizontalDatum>(p, f.date);
				}
				else
					return inversePositionVectorTransform<HorizontalDatum>(p);
			}

			/**
			 * @brief		convert ITRF frame to an ellipsoidal ecef frame.
			 * @details		Uses a time-dependent 14-parameter helmert transform for the conversion.
			 * @tparam		Args	arguments not used by this conversion, but which may be passed
			 *						down from the conversion dispatcher.
			 * @param[in]	p		position vector in ECEF coordinates
			 * @param[in]	f		additional metadata about the frame of reference for the conversion.
			 * @returns		position vector in ECEF coordinates
			 */
			template<class... Args>
			static constexpr tuple_type convertFromBaseFrame(const base_tuple_type& p, const FrameData& f, Args...)
			{
				if (f.date != 0_yr)
				{
					return positionVectorTransform<HorizontalDatum>(p, f.date);
				}

				return positionVectorTransform<HorizontalDatum>(p);
			}
		};

		/**
		 * @brief		Geodetic coordinates, using the ellipsoid as the reference for height
		 * @details		https://en.wikipedia.org/wiki/Reference_ellipsoid#Coordinates
		 */
		template<class HorizontalDatum>
		struct Geodetic2DFrame : frameOfReference<HorizontalDatum, ECEFFrame<HorizontalDatum>, SphericalTuple>
		{
			using axes            = traits::detail::spherical_axes<angles::Latitude, angles::Longitude, heights::Ellipsoidal>;
			using tuple_type      = frameOfReference<HorizontalDatum, ECEFFrame<HorizontalDatum>, SphericalTuple>::tuple_type;
			using base_tuple_type = frameOfReference<HorizontalDatum, ECEFFrame<HorizontalDatum>, SphericalTuple>::base_frame_type::tuple_type;

			/**
			 * @brief		converts Geodetic coordinates to ECEF coordinates
			 * @details		Source: IOPG Geomatics Guidance Not 7.2 "Coordinate Conversions and Transformations Including Formulae" pg. 94
			 *				This is the authoritative source per: http://gis.stackexchange.com/questions/176089/exact-conversion-of-ecef-to-geodetic-coordinates
			 * @note		All altitudes are referenced to the ellipsoid.
			 * @param[in]	point tuple containing (in order):
			 *				latitude, -90 to 90 degrees. Equivalent angles of other units are also accepted.
			 *				longitude, -180 to 180. Equivalent angles of other units are also accepted.
			 *				height, in meters, referenced to the vertical datum of `Datum`.
			 * @returns		tuple of (x,y,z) ECEF values, in meters.
			 */
			template<class... Args>
			static constexpr base_tuple_type convertToBaseFrame(const tuple_type& point, Args...)
			{
				const auto [latitude, longitude, height] = axes::components(point);
				const auto phi    = latitude.to<degrees<>>();
				const auto lambda = longitude.to<degrees<>>();
				const auto h      = height.to<meters<>>();

				auto a  = traits::horizontal_datum_traits<HorizontalDatum>::reference_ellipsoid::a();
				auto e2 = traits::horizontal_datum_traits<HorizontalDatum>::reference_ellipsoid::e2();

				auto N_phi = a / sqrt(1.0 - e2 * pow<2>(frame_math::sin(phi)));

				auto x = (N_phi + h) * frame_math::cos(phi) * frame_math::cos(lambda);
				auto y = (N_phi + h) * frame_math::cos(phi) * frame_math::sin(lambda);
				auto z = (N_phi * (1.0 - e2) + h) * frame_math::sin(phi);

				return base_tuple_type(x, y, z);
			}

			/**
			 * @brief		converts ECEF coordinates to geodetic coordinates
			 * @details		Source: IOPG Geomatics Guidance Not 7.2 "Coordinate Conversions and Transformations Including Formulae" pg. 94
			 *				This is the authoritative source per: http://gis.stackexchange.com/questions/176089/exact-conversion-of-ecef-to-geodetic-coordinates
			 * @note			All altitudes are referenced to the ellipsoid.
			 * @param[in]	point tuple containing (in order):
			 *				x, in meters
			 *				y, in meters
			 *				z, in meters
			 * @returns		tuple of (lat, long, alt) values, in degrees/meters relative to the ellipsoid.
			 */
			template<class... Args>
			static constexpr tuple_type convertFromBaseFrame(const base_tuple_type& point, Args...)
			{
				auto X(std::get<0>(point));
				auto Y(std::get<1>(point));
				auto Z(std::get<2>(point));

				auto a  = traits::horizontal_datum_traits<HorizontalDatum>::reference_ellipsoid::a();
				auto b  = traits::horizontal_datum_traits<HorizontalDatum>::reference_ellipsoid::b();
				auto e2 = traits::horizontal_datum_traits<HorizontalDatum>::reference_ellipsoid::e2();

				// Longitude is arbitrary on the polar axis. At the centre choose the equatorial
				// representation, which maps back to (0, 0, 0) with height -a.
				if (X.raw() == 0 && Y.raw() == 0)
				{
					if (Z.raw() == 0)
						return {0_deg, 0_deg, -a};
					return {Z.raw() < 0 ? -90_deg : 90_deg, 0_deg, frame_math::abs(Z) - b};
				}

				const auto p = frame_math::hypot(X, Y);
				if (Z.raw() == 0)
					return {0_deg, frame_math::atan2(Y, X), p - a};

				const auto phi = latitude(p, Z, a, b, e2);

				// Use the better-conditioned component of the normal, including near either pole.
				const auto s = frame_math::sin(phi);
				const auto c = frame_math::cos(phi);
				const auto v = a / sqrt(1.0 - e2 * pow<2>(s));
				const auto h = frame_math::abs(s) > frame_math::abs(c) ? Z / s - v * (1.0 - e2) : p / c - v;
				return axes::point(angles::Latitude{phi}, angles::Longitude{frame_math::atan2(Y, X)}, h);
			}

		private:
			[[nodiscard]] static constexpr radians<> latitude(meters<> p, meters<> Z, meters<> a, meters<> b, dimensionless<> e2)
			{
				// Deep inside the ellipsoid the short surface approximation can select the wrong
				// normal. Bracket the normal in the hemisphere of Z, where the residual changes sign.
				if (p < a * 0.5 && frame_math::abs(Z) < b * 0.5)
				{
					radians<> lo = 0_deg;
					radians<> hi = 90_deg;
					for (int i = 0; i <= std::numeric_limits<double>::digits; ++i)
					{
						const auto mid = (lo + hi) * 0.5;
						const auto s   = frame_math::sin(mid);
						const auto c   = frame_math::cos(mid);
						const auto v   = a / sqrt(1.0 - e2 * pow<2>(s));
						if (p * s < (frame_math::abs(Z) + e2 * v * s) * c)
							lo = mid;
						else
							hi = mid;
					}
					return Z.raw() < 0 ? -hi : hi;
				}

				// Refine the reduced latitude once for points far above the ellipsoid. Carry its
				// sine and cosine as a normalized pair, avoiding a trig round trip at each step.
				const auto normal = [&](meters<> z, meters<> r)
				{
					const auto d = frame_math::hypot(z, r);
					return std::pair{Z + e2 / (1.0 - e2) * b * pow<3>(z / d), p - e2 * a * pow<3>(r / d)};
				};
				const auto [z0, r0] = normal(Z, p * (b / a));
				const auto [z1, r1] = normal(z0 * (b / a), r0);
				return frame_math::atan2(z1, r1);
			}
		};

		/**
		 * @brief		Geodetic coordinates, using the provided vertical datum as the reference for height
		 * @details		https://en.wikipedia.org/wiki/Reference_ellipsoid#Coordinates
		 */
		template<class Datum>
		struct Geodetic3DFrame : frameOfReference<Datum, Geodetic2DFrame<typename traits::datum_traits<Datum>::horizontal_datum>, SphericalTuple>
		{
			using axes = traits::detail::spherical_axes<angles::Latitude, angles::Longitude, heights::kind_for<Datum>>;
			using base_axes = typename Geodetic2DFrame<typename traits::datum_traits<Datum>::horizontal_datum>::axes;
			using tuple_type = frameOfReference<Datum, Geodetic2DFrame<typename traits::datum_traits<Datum>::horizontal_datum>, SphericalTuple>::tuple_type;
			using base_tuple_type = frameOfReference<Datum, Geodetic2DFrame<typename traits::datum_traits<Datum>::horizontal_datum>, SphericalTuple>::
			        base_frame_type::tuple_type;

			template<class... Args>
			static constexpr base_tuple_type convertToBaseFrame(const tuple_type& point, Args...)
			{
				if constexpr (std::same_as<axes, base_axes>)
					return point;
				else
				{
					const auto [lat, lon, height] = typename axes::components(point);
					return base_axes::point(lat, lon, convertToEllipsoidHeight<typename datum_traits<Datum>::vertical_datum>(
					        lat.template to<degrees<>>(), lon.template to<degrees<>>(), height));
				}
			}

			template<class... Args>
			static constexpr tuple_type convertFromBaseFrame(const base_tuple_type& point, Args...)
			{
				if constexpr (std::same_as<axes, base_axes>)
					return point;
				else
				{
					const auto [lat, lon, height] = typename base_axes::components(point);
					return axes::point(lat, lon, convertFromEllipsoidHeight<typename datum_traits<Datum>::vertical_datum>(
					        lat.template to<degrees<>>(), lon.template to<degrees<>>(), height));
				}
			}
		};

		/**
		 * @brief		East-North-Up frame of reference
		 * @details
		 */
		template<class Datum>
		struct ENUFrame : frameOfReference<Datum, ECEFFrame<ecef_horizontal_datum_t<Datum>>, CartesianTuple>
		{
			using tuple_type      = CartesianTuple;
			using base_tuple_type = CartesianTuple;

			/// A free vector changes basis without translating either endpoint.
			/// https://en.wikipedia.org/wiki/Geographic_coordinate_conversion#From_ECEF_to_ENU
			[[nodiscard]] static constexpr base_tuple_type rotateToECEF(const tuple_type& enu, const FrameData& f)
			{
				const auto [E, N, U] = enu;
				const auto phi       = std::get<0>(f.origin);
				const auto lambda    = std::get<1>(f.origin);
				const auto radial    = U * frame_math::cos(phi) - N * frame_math::sin(phi);
				return {-E * frame_math::sin(lambda) + radial * frame_math::cos(lambda),
				         E * frame_math::cos(lambda) + radial * frame_math::sin(lambda),
				         N * frame_math::cos(phi) + U * frame_math::sin(phi)};
			}

			/// Inverse rotation, the transpose of the ENU-to-ECEF basis.
			[[nodiscard]] static constexpr tuple_type rotateFromECEF(const base_tuple_type& xyz, const FrameData& f)
			{
				const auto [X, Y, Z] = xyz;
				const auto phi       = std::get<0>(f.origin);
				const auto lambda    = std::get<1>(f.origin);
				const auto radial    = X * frame_math::cos(lambda) + Y * frame_math::sin(lambda);
				return {-X * frame_math::sin(lambda) + Y * frame_math::cos(lambda),
				         Z * frame_math::cos(phi) - radial * frame_math::sin(phi),
				         Z * frame_math::sin(phi) + radial * frame_math::cos(phi)};
			}

			template<class... Args>
			static constexpr base_tuple_type convertToBaseFrame(const tuple_type& point, const FrameData& f, Args...)
			{
				return originECEF(f) + rotateToECEF(point, f);
			}

			template<class... Args>
			static constexpr tuple_type convertFromBaseFrame(const base_tuple_type& point, const FrameData& f, Args...)
			{
				const auto origin = originECEF(f);
				// Compare stored components before a fused multiply-subtract can retain a residual.
				if (point.x().raw() == origin.x().raw() && point.y().raw() == origin.y().raw() && point.z().raw() == origin.z().raw())
					return {};
				return rotateFromECEF(point - origin, f);
			}

		private:
			/// Only the point translation needs an ellipsoid height. Keep the stored origin in its own datum.
			[[nodiscard]] static constexpr base_tuple_type originECEF(const FrameData& f)
			{
				using Ellipsoidal = Geodetic2DFrame<ecef_horizontal_datum_t<Datum>>;
				if constexpr (traits::is_datum<Datum>)
					return Ellipsoidal::convertToBaseFrame(Geodetic3DFrame<Datum>::convertToBaseFrame(f.origin));
				else
					return Ellipsoidal::convertToBaseFrame(f.origin);
			}
		};

		/**
		 * @brief		North-East-down frame of reference
		 * @details
		 */
		template<class HorizontalDatum>
		struct NEDFrame : frameOfReference<HorizontalDatum, ENUFrame<HorizontalDatum>, CartesianTuple>
		{
			using tuple_type      = frameOfReference<HorizontalDatum, ENUFrame<HorizontalDatum>, CartesianTuple>::tuple_type;
			using base_tuple_type = frameOfReference<HorizontalDatum, ENUFrame<HorizontalDatum>, CartesianTuple>::base_frame_type::tuple_type;

			template<class... Args>
			static constexpr base_tuple_type convertToBaseFrame(const tuple_type& point, const FrameData&, Args...)
			{
				const auto [north, east, down] = point;
				return {east, north, -down};
			}

			template<class... Args>
			static constexpr tuple_type convertFromBaseFrame(const base_tuple_type& point, const FrameData& data, Args...)
			{
				// Swapping north and east and reversing the vertical axis is its own inverse.
				return convertToBaseFrame(point, data);
			}

			[[nodiscard]] static constexpr CartesianTuple rotateToECEF(const tuple_type& ned, const FrameData& f)
			{
				return ENUFrame<HorizontalDatum>::rotateToECEF(convertToBaseFrame(ned, f), f);
			}

			[[nodiscard]] static constexpr tuple_type rotateFromECEF(const CartesianTuple& xyz, const FrameData& f)
			{
				return convertFromBaseFrame(ENUFrame<HorizontalDatum>::rotateFromECEF(xyz, f), f);
			}
		};

		/**
		 * @brief		Azimuth, Elevation, and Range
		 * @details		Presents a location as an Azimuth angle (from North), an elevation angle (from horizontal),
		 *				and a slant range from an arbitrary observation point (geodetic), in the locally-level
		 *				North-East-Down frame of the observer.
		 */
		template<class HorizontalDatum>
		struct AERFrame : frameOfReference<HorizontalDatum, NEDFrame<HorizontalDatum>, SphericalTuple>
		{
			using axes            = traits::detail::spherical_axes<angles::Azimuth, angles::Elevation, ranges::Euclidean>;
			using tuple_type      = SphericalTuple;
			using base_tuple_type = typename NEDFrame<HorizontalDatum>::tuple_type;

			/// Express a look angle and range in the observer's north, east and down axes.
			template<class... Args>
			static constexpr base_tuple_type convertToBaseFrame(const tuple_type& point, const FrameData&, Args...)
			{
				// source: http://gis.stackexchange.com/questions/58923/calculate-view-angle/

				const auto [az, el, distance] = axes::components(point);
				const auto azimuth   = az.to<degrees<>>();
				const auto elevation = el.to<degrees<>>() + 90_deg;
				const auto range     = distance.to<meters<>>();

				// find the local NED cartesian coordinates
				auto n = range * frame_math::cos(azimuth) * frame_math::sin(elevation);
				auto e = range * frame_math::sin(azimuth) * frame_math::sin(elevation);
				auto d = range * frame_math::cos(elevation);

				return base_tuple_type(n, e, d);
			}

			/// Azimuth runs clockwise from north. A vertical sightline has zero azimuth by convention.
			template<class... Args>
			static constexpr tuple_type convertFromBaseFrame(const base_tuple_type& point, const FrameData&, Args...)
			{
				const auto [north, east, down] = point;
				const auto horizontal = frame_math::hypot(north, east);
				const auto range      = frame_math::hypot(horizontal, down);
				if (range == 0_m)
					return {};

				degrees<> azimuth = horizontal == 0_m ? 0_deg : degrees<>(frame_math::atan2(east, north));
				if (azimuth < 0_deg)
					azimuth += 360_deg;
				// Retain small horizontal offsets even when down / range rounds to +/-1.
				return axes::point(azimuth, angles::Elevation{frame_math::atan2(-down, horizontal)}, range);
			}
		};
	}    // namespace coordinateFrames

	//------------------------------------------
	//	FRAME OF REFERNCE TRAITS CLASS
	//------------------------------------------

	inline namespace traits
	{
		namespace detail
		{
			/**
			 * @brief		Traits class defining properties of Units.
			 * @details
			 */
			template<class Frame, typename = void>
			struct frame_traits
			{
				using base_frame_type = void;
				using datum_type      = void;
				using tuple_type      = void;
			};

			template<class Frame>
			    requires requires {
				    typename Frame::base_frame_type;
				    typename Frame::datum_type;
				    typename Frame::tuple_type;
			    }
			struct frame_traits<Frame, void>
			{
				using base_frame_type = Frame::base_frame_type;
				using datum_type      = Frame::datum_type;
				using tuple_type      = Frame::tuple_type;
			};
		}    // namespace detail

		template<class Frame>
		struct frame_traits : detail::frame_traits<Frame>
		{
		};
	}    // namespace traits

	//------------------------------------------
	//	FRAME OF REFERENCE TYPE TRAITS
	//------------------------------------------

	inline namespace traits
	{
		/**
		 * @brief		Trait which tests that a class has an `base_frame_type` typedef which represents the base frame used in coordinate conversions.
		 * @details		Since `base_frame_type` needs to be a `frame_of_reference`, but is used in the definition, the best we can do is
		 *				check that it's not void, or we'd end up in a chicken/egg situation.
		 */
		template<typename T, template<class> class Traits = frame_traits>
		inline constexpr bool has_base_frame_type = !std::is_same_v<typename Traits<T>::base_frame_type, void>;

		/**
		 * @brief		Trait which tests that a class has a `datum_type` typedef which represents the datum used by the coordinate frame
		 * @details		`datum_type` may represent a horizontal datum, or a 3D datum, but `is_horizontal_datum` will return true for both,
		 *				so that's the test we'll use.
		 */
		template<typename T, template<class> class Traits = frame_traits>
		concept has_datum_type = is_horizontal_datum<typename Traits<T>::datum_type>;

		/**
		 * @brief		Trait which tests that a class has a `tuple_type` typedef which represents the type of data the frame converts from
		 * @details		A frame's tuple type is either a heterogeneous `std::tuple` (spherical/orientation frames) or a
		 *				`Vector3` (the Cartesian frames, whose points carry vector algebra); both are three-element and
		 *				tuple-protocol-conforming, so either satisfies the frame concept.
		 */
		template<typename T, template<class> class Traits = frame_traits>
		concept has_tuple_type = is_specialization_of<std::tuple, typename Traits<T>::tuple_type>::value
		                      || is_specialization_of<Vector3, typename Traits<T>::tuple_type>::value;

		// A time-dependent edge can require explicit data without adding state to every point.
		template<class Frame>
		struct conversion_metadata { using type = FrameData; };

		template<class Frame>
		    requires requires { typename Frame::conversion_data; }
		struct conversion_metadata<Frame> { using type = typename Frame::conversion_data; };

		template<class Frame, class Data>
		concept accepts_conversion_data = !requires { typename Frame::conversion_data; } ||
		                                  std::same_as<std::remove_cvref_t<Data>, typename Frame::conversion_data>;

		/**
		 * @brief		Tests that a class has a `convertToBaseFrame` static function.
		 * @details		The requirements are:
		 * 				- takes in inputs of const std::tuple<T,T,T>&, where T is a unit_t type.
		 * 				- returns std::tuple<T,T,T>, where T is a unit_t type.
		 * 				- is static
		 */
		template<class Frame>
		concept has_convertToBaseFrame = requires(const typename frame_traits<Frame>::tuple_type& p, const typename conversion_metadata<Frame>::type& f) {
			{ Frame::convertToBaseFrame(p, f) } -> std::same_as<typename frame_traits<typename frame_traits<Frame>::base_frame_type>::tuple_type>;
		};

		/**
		 * @brief		Tests that a class has a `convertFromBaseFrame` static function.
		 * @details		The requirements are:
		 * 				- takes in inputs of const std::tuple<T,T,T>&, where T is a unit_t type.
		 * 				- returns std::tuple<T,T,T>, where T is a unit_t type.
		 * 				- is static
		 */
		template<class Frame>
		concept has_convertFromBaseFrame =
		        requires(const typename frame_traits<typename frame_traits<Frame>::base_frame_type>::tuple_type& p, const typename conversion_metadata<Frame>::type& f) {
			        { Frame::convertFromBaseFrame(p, f) } -> std::same_as<typename frame_traits<Frame>::tuple_type>;
		        };

		template<class Frame, class FD>
		concept has_convertToBaseFrame_with = requires(const typename frame_traits<Frame>::tuple_type& p, const FD& f) {
			{ Frame::convertToBaseFrame(p, f) } -> std::same_as<typename frame_traits<typename frame_traits<Frame>::base_frame_type>::tuple_type>;
		};

		template<class Frame, class FD>
		concept has_convertFromBaseFrame_with =
		        requires(const typename frame_traits<typename frame_traits<Frame>::base_frame_type>::tuple_type& p, const FD& f) {
			        { Frame::convertFromBaseFrame(p, f) } -> std::same_as<typename frame_traits<Frame>::tuple_type>;
		        };

		/**
		 * @brief		Tests whether a type represents a frame of reference.
		 * @details		A frame of reference must:
		 * 				- be default constructible
		 * 				- have a `base_frame_type` typedef, representing the base coordinate frame used
		 * 				  in conversion.
		 * 				- has a `datum_type` typedef, representing the datum of the frame of reference.
		 * 				- has a `tuple_type` typedef, representing the tuple of values the frame can
		 *				  convert from.
		 * 				- has a `convertToBaseFrame` or `convertToBase` static member. See
		 *				  has_convertToBaseFrame for function requirements.
		 * 				- has a `convertFromBaseFrame` or `convertFromBase` static member.
		 *				  See has_convertToBase for function requirements.
		 */
		template<class T>
		concept is_frame_of_reference = std::is_default_constructible_v<T> && has_base_frame_type<T> && has_datum_type<T> && has_tuple_type<T> &&
		                                has_convertToBaseFrame<T> && has_convertFromBaseFrame<T>;

		/**
		 * @brief		Tests whether a frame of reference type is a base frame
		 * @details		a base frame is defined as any frame whose base_frame_type is itself, e.g. ECEFFrame.
		 */
		template<class T>
		concept is_base_frame = is_frame_of_reference<T> &&
		                        // has the same type as it's base unit, i.e. is the base unit
		                        std::is_same_v<std::decay_t<T>, std::decay_t<typename frame_traits<T>::base_frame_type>>;

		/**
		 * @brief		Returns the lowest base frame type of a frame of reference
		 * @details		Recursively searches down the base_frame_type tree until the fundamental base frame
		 *				is found.
		 */
		template<typename T>
		    requires(is_frame_of_reference<T>)
		struct lowest_base_frame
		{
			using type = typename lowest_base_frame<typename frame_traits<T>::base_frame_type>::type;
		};

		template<typename T>
		    requires(is_frame_of_reference<T> && is_base_frame<T>)
		struct lowest_base_frame<T>
		{
			using type = T;
		};

		/**
		 * @brief		Trait which tests if two frames of reference are convertible to each other.
		 * @details		To be convertible, both types must be frames of reference, and they must have the
		 *				same lowest base frame.
		 */
		template<typename Frame1, typename Frame2>
		concept is_convertible_frame = is_frame_of_reference<Frame1> && is_frame_of_reference<Frame2> &&
		                               std::is_same_v<std::decay_t<typename lowest_base_frame<typename frame_traits<Frame1>::base_frame_type>::type>,
		                                              std::decay_t<typename lowest_base_frame<typename frame_traits<Frame2>::base_frame_type>::type>>;

		/**
		 * @brief		Trait which tests whether two reference frames are identical
		 * @details
		 */
		template<typename Frame1, typename Frame2>
		concept is_same_frame = is_frame_of_reference<Frame1> && is_frame_of_reference<Frame2> && std::is_same_v<std::decay_t<Frame1>, std::decay_t<Frame2>>;

		/**
		 * @brief		Trait which tests whether a frame of reference is Cartesian
		 * @details
		 */
		template<typename T>
		concept is_cartesian_frame = std::is_same_v<CartesianTuple, std::decay_t<typename frame_traits<T>::tuple_type>>;

		/**
		 * @brief		Whether a frame is a LOCAL (tangent) frame -- one anchored at an origin it carries in
		 *				`FrameData.origin`, as opposed to a global frame (ECEF, geodetic) that has no origin.
		 * @details		The local frames (ENU, NED, AER) read `f.origin` in their `convertToBaseFrame`; a point
		 *				in one of them adopts an origin and converts through an ECEF intermediate, whereas a point
		 *				in a global frame converts in one hop. `Coordinate`'s converting constructor branches on
		 *				this trait. `false` by default; `true` for the tangent frames.
		 */
		template<typename Frame>
		inline constexpr bool is_local_frame = false;
		template<class HorizontalDatum>
		inline constexpr bool is_local_frame<coordinateFrames::ENUFrame<HorizontalDatum>> = true;
		template<class HorizontalDatum>
		inline constexpr bool is_local_frame<coordinateFrames::NEDFrame<HorizontalDatum>> = true;
		template<class HorizontalDatum>
		inline constexpr bool is_local_frame<coordinateFrames::AERFrame<HorizontalDatum>> = true;

		// Adapters for concept predicates used where a trait class template is required.
		template<class T>
		struct is_frame_of_reference_trait : std::bool_constant<is_frame_of_reference<T>>
		{
		};

		template<typename T1, typename T2>
		struct is_same_frame_trait : std::bool_constant<is_same_frame<T1, T2>>
		{
		};

		template<class T>
		struct is_cartesian_frame_trait : std::bool_constant<is_cartesian_frame<T>>
		{
		};

		namespace detail
		{
			/// The parent-accessor for a frame node: its `base_frame_type`. This is the graph edge the generic
			/// `depth`/`least_common_ancestor` climb. A different node graph (e.g. a kind graph whose parent is
			/// its base kind) supplies its own accessor with the same `::type` shape, and the SAME algorithm
			/// below serves both.
			template<typename U>
			struct frame_parent
			{
				using type = typename frame_traits<U>::base_frame_type;
			};

			/// A body attached to a tangent frame depends on that frame's origin too.
			template<class Frame>
			consteval bool usesLocalOrigin()
			{
				if constexpr (is_local_frame<Frame>)
					return true;
				else if constexpr (is_base_frame<Frame>)
					return false;
				else
					return usesLocalOrigin<typename frame_parent<Frame>::type>();
			}

			/// Depth of a node above the graph root, generic over a `Parent` accessor. A node is the root when
			/// its parent is itself; otherwise the depth is one more than its parent's. Written as two partial
			/// specializations (root vs non-root) rather than one recursive initializer: MSVC cannot resolve a
			/// `static constexpr value` that refers to `depth<parent>::value` of the still-incomplete class.
			template<typename U, template<class> class Parent = frame_parent, bool IsRoot = std::same_as<typename Parent<U>::type, U>>
			struct depth;

			// root: the node is its own parent
			template<typename U, template<class> class Parent>
			struct depth<U, Parent, true>
			{
				static constexpr int value = 0;
			};

			// non-root: one hop above the parent's depth
			template<typename U, template<class> class Parent>
			struct depth<U, Parent, false>
			{
				static constexpr int value = depth<typename Parent<U>::type, Parent>::value + 1;
			};

			/**
			 * @brief		Least common ancestor of two nodes, generic over a parent graph.
			 * @details		A purely type-level computation over ANY single-parent tree: the `Parent` accessor
			 *				supplies each node's parent edge, so one algorithm serves both the frame graph
			 *				(`Parent = frame_parent`) and a same-dimension kind graph. `Trait<T>::value` selects
			 *				which nodes count as valid ancestors (e.g. any frame, or only Cartesian frames), so a
			 *				meeting node that fails the predicate keeps climbing.
			 * @tparam		U		first node.
			 * @tparam		V		second node.
			 * @tparam		Trait	predicate a node must satisfy to be an accepted ancestor.
			 * @tparam		Parent	the parent-accessor defining the graph edges.
			 */
			template<typename U, typename V, template<class> class Trait, template<class> class Parent = frame_parent>
			struct least_common_ancestor
			{
			private:
				template<typename A, typename B>
				struct impl;    // primary

				//-------------------------------------------------------------------------
				// Case 1a: A == B and Trait<A>::value => A is the answer
				//-------------------------------------------------------------------------
				template<typename A>
				    requires Trait<A>::value
				struct impl<A, A>
				{
					using type = A;
				};

				//-------------------------------------------------------------------------
				// Case 1b: A == B and Trait<A>::value == false => climb
				//-------------------------------------------------------------------------
				template<typename A>
				    requires(!Trait<A>::value)
				struct impl<A, A>
				{
					using A_base = Parent<A>::type;
					using type   = impl<A_base, A_base>::type;
				};

				//-------------------------------------------------------------------------
				// Case 2: depths differ, climb the deeper one
				//-------------------------------------------------------------------------
				template<typename A, typename B>
				    requires(depth<A, Parent>::value < depth<B, Parent>::value)
				struct impl<A, B>
				{
					using B_base = Parent<B>::type;
					using type   = impl<A, B_base>::type;
				};

				template<typename A, typename B>
				    requires(depth<B, Parent>::value < depth<A, Parent>::value)
				struct impl<A, B>
				{
					using A_base = Parent<A>::type;
					using type   = impl<A_base, B>::type;
				};

				//-------------------------------------------------------------------------
				// Case 3: same depth, not equal: climb both
				//-------------------------------------------------------------------------
				template<typename A, typename B>
				    requires(!std::is_same_v<A, B> && (depth<A, Parent>::value == depth<B, Parent>::value))
				struct impl<A, B>
				{
					using A_base = Parent<A>::type;
					using B_base = Parent<B>::type;
					using type   = impl<A_base, B_base>::type;
				};

			public:
				using type = impl<U, V>::type;
			};
		}    // namespace detail

		/**
		 * @brief		Trait which determines the least common ancestor of two frames of reference.
		 * @details		The ancestor is referenced by the `type` member typedef.
		 */
		template<typename T1, typename T2, template<class> class Trait = is_frame_of_reference_trait>
		struct least_common_ancestor : detail::least_common_ancestor<T1, T2, Trait>
		{
		};

		/**
		 * @brief		Trait which determines the least common ancestor of two frames of reference which itself is a Cartesian Frame.
		 * @details		The ancestor is referenced by the `type` member typedef.
		 */
		template<typename T1, typename T2, template<class> class Trait = is_cartesian_frame_trait>
		struct least_common_cartesian_ancestor : detail::least_common_ancestor<T1, T2, Trait>
		{
		};
	}    // namespace traits

	//----------------------------------
	//	DISPATCHERS - DON'T CALL THESE
	//----------------------------------

	namespace dispatchers
	{
		/**
		 * @brief		Conversion overload for when the two frames are the same.
		 * @details		Returns the original frame, performing unit conversions if necessary.
		 */
		template<class FrameFrom, class FrameTo, class FrameData>
		    requires is_same_frame<FrameFrom, FrameTo>
		constexpr frame_traits<FrameTo>::tuple_type convertToBase(const typename frame_traits<FrameFrom>::tuple_type& p, const FrameData&)
		{
			return typename frame_traits<FrameTo>::tuple_type(std::get<0>(p), std::get<1>(p), std::get<2>(p));
			// this should handle unit conversions if necessary
		};

		/**
		 * @brief		Conversion overload for when the two frames are different.
		 * @details		Recursively converts `FrameFrom` towards `FrameTo`.
		 */
		template<class FrameFrom, class FrameTo, class FrameData>
		    requires(!is_same_frame<FrameFrom, FrameTo>) && has_convertToBaseFrame_with<FrameFrom, FrameData>
		constexpr frame_traits<FrameTo>::tuple_type convertToBase(const typename frame_traits<FrameFrom>::tuple_type& p, const FrameData& f)
		{
			using NextFrameFrom = typename frame_traits<FrameFrom>::base_frame_type;
			return convertToBase<NextFrameFrom, FrameTo>(FrameFrom::convertToBaseFrame(p, f), f);
		};

		/**
		 * @brief		Conversion overload for when the two frames are the same.
		 * @details		Returns the original frame, performing unit conversions if necessary.
		 */
		template<class FrameFrom, class FrameTo, class FrameData>
		    requires is_same_frame<FrameFrom, FrameTo>
		constexpr frame_traits<FrameTo>::tuple_type convertFromBase(const typename frame_traits<FrameFrom>::tuple_type& p, const FrameData&)
		{
			return typename frame_traits<FrameTo>::tuple_type(std::get<0>(p), std::get<1>(p), std::get<2>(p));
			// this should handle unit conversions if necessary
		};

		/**
		 * @brief		Conversion overload for when the two frames are different.
		 * @details		Recursively converts `FrameFrom` towards `FrameTo`.
		 */
		template<class FrameFrom, class FrameTo, class FrameData>
		    requires(!is_same_frame<FrameFrom, FrameTo>) && has_convertFromBaseFrame_with<FrameTo, FrameData>
		constexpr frame_traits<FrameTo>::tuple_type convertFromBase(const typename frame_traits<FrameFrom>::tuple_type& p, const FrameData& f)
		{
			using NextFrameTo = typename frame_traits<FrameTo>::base_frame_type;
			return FrameTo::convertFromBaseFrame(convertFromBase<FrameFrom, NextFrameTo>(p, f), f);
		};

		/// Walk the graph once the common frame has been established.
		template<class From, class Through, class To, class FromData, class ToData>
		constexpr auto convertVia(const typename frame_traits<From>::tuple_type& point, const FromData& from, const ToData& to)
		{
			return convertFromBase<Through, To>(convertToBase<From, Through>(point, from), to);
		}
	}    // namespace dispatchers

	//----------------------------------
	//	CONVERSION FUNCTIONS
	//----------------------------------

	/**
	 * @brief
	 * @details
	 * @tparam		FrameFrom
	 * @tparam		FrameTo
	 * @tparam		FrameDataFrom	Frame metadata, as required by `FrameFrom::convertToBaseFrame`. Can be any class derived from `frameData`.
	 * @tparam		FrameDataTo
	 */
	template<is_frame_of_reference FrameFrom, is_frame_of_reference FrameTo, class FrameDataFrom = FrameData, class FrameDataTo = FrameData>
	    requires(traits::accepts_conversion_data<FrameFrom, FrameDataFrom> && traits::accepts_conversion_data<FrameTo, FrameDataTo>)
	constexpr frame_traits<FrameTo>::tuple_type
	convert(const typename frame_traits<FrameFrom>::tuple_type& p, const FrameDataFrom& frameDataFrom, const FrameDataTo& frameDataTo)
	{
		using IntermediateFrame = least_common_ancestor<FrameFrom, FrameTo>::type;

		// A shared local frame type need not share an origin. Only the horizontal ECEF
		// frame is common in that case, even for an ENU-to-ENU conversion.
		if constexpr (traits::detail::usesLocalOrigin<IntermediateFrame>())
		{
			const FrameData& from = frameDataFrom;
			const FrameData& to   = frameDataTo;
			if (from.origin != to.origin)
			{
				using Datum = typename frame_traits<IntermediateFrame>::datum_type;
				using Ecef  = coordinateFrames::ECEFFrame<ecef_horizontal_datum_t<Datum>>;
				return dispatchers::convertVia<FrameFrom, Ecef, FrameTo>(p, frameDataFrom, frameDataTo);
			}
		}

		return dispatchers::convertVia<FrameFrom, IntermediateFrame, FrameTo>(p, frameDataFrom, frameDataTo);
	}

	template<is_frame_of_reference FrameFrom, is_frame_of_reference FrameTo, class FrameDataFrom = FrameData, class FrameDataTo = FrameData>
	    requires(traits::accepts_conversion_data<FrameFrom, FrameDataFrom> && traits::accepts_conversion_data<FrameTo, FrameDataTo>)
	constexpr frame_traits<FrameTo>::tuple_type convert(const typename frame_traits<FrameFrom>::tuple_type& p)
	{ return convert<FrameFrom, FrameTo, FrameDataFrom, FrameDataTo>(p, FrameDataFrom{}, FrameDataTo{}); }

	template<is_frame_of_reference FrameFrom, is_frame_of_reference FrameTo, class FrameDataFrom = FrameData, class FrameDataTo = FrameData>
	    requires(std::is_constructible_v<FrameDataTo, FrameDataFrom> && traits::accepts_conversion_data<FrameFrom, FrameDataFrom> && traits::accepts_conversion_data<FrameTo, FrameDataTo>)
	constexpr frame_traits<FrameTo>::tuple_type convert(const typename frame_traits<FrameFrom>::tuple_type& p, const FrameDataFrom& frameDataFrom)
	{ return convert<FrameFrom, FrameTo, FrameDataFrom, FrameDataTo>(p, frameDataFrom, FrameDataTo(frameDataFrom)); }

	// A direct edge with its own metadata only needs that one input.
	template<is_frame_of_reference From, is_frame_of_reference To, class Data>
	    requires((std::same_as<typename frame_traits<From>::base_frame_type, To> && std::same_as<Data, typename From::conversion_data>) ||
	             (std::same_as<typename frame_traits<To>::base_frame_type, From> && std::same_as<Data, typename To::conversion_data>))
	[[nodiscard]] constexpr typename frame_traits<To>::tuple_type convert(const typename frame_traits<From>::tuple_type& p, const Data& at)
	{
		if constexpr (std::same_as<typename frame_traits<From>::base_frame_type, To>)
			return convert<From, To>(p, at, FrameData{});
		else
			return convert<From, To>(p, FrameData{}, at);
	}

	// Convert each axis before entering the frame graph. MSVC 19.52 /O2 can reuse
	// the second angle for both axes when this step is inlined into the projection.
	namespace dispatchers
	{
		template<class A, class B, class H>
#if defined(_MSC_VER) && !defined(__clang__)
		__declspec(noinline)
#endif
		constexpr SphericalTuple sphericalComponents(const std::tuple<A, B, H>& point)
		{
			const degrees<> first  = std::get<0>(point);
			const degrees<> second = std::get<1>(point);
			const meters<>  length = std::get<2>(point);
			return {first, second, length};
		}
	}

	template<is_frame_of_reference FrameFrom, is_frame_of_reference FrameTo, class... Metadata, class A, class B, class H, class... Data>
	    requires std::same_as<typename frame_traits<FrameFrom>::tuple_type, SphericalTuple> &&
	             (!std::same_as<std::tuple<A, B, H>, SphericalTuple>) &&
	             std::convertible_to<const std::tuple<A, B, H>&, SphericalTuple> &&
	             requires(const SphericalTuple& p, const Data&... data) { convert<FrameFrom, FrameTo, Metadata...>(p, data...); }
	constexpr frame_traits<FrameTo>::tuple_type convert(const std::tuple<A, B, H>& point, const Data&... data)
	{
		return convert<FrameFrom, FrameTo, Metadata...>(dispatchers::sphericalComponents(point), data...);
	}

}    // namespace coordinates

#endif    // framesOfReference_h__
