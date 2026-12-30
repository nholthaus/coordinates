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
// A frame-tagged geometric vector. `Vector<Frame, Unit>` is a directed quantity expressed in a coordinate
// frame -- the free-vector counterpart to `Coordinate<Frame, Tuple>`. It composes the frame-agnostic
// `Vector3<Unit>` (the algebra + optional Eigen interop) with a frame tag and the frame data (the
// origin a local/tangent frame is anchored to, and the observation date). It satisfies the `is_vector`
// concept. A free vector has no position. Fixed mounts and local axes rotate its components, and datum
// changes apply the Helmert rotation and scale without translating the vector. This is a change of
// basis only, even for a velocity. Custom frames can use the difference of two transformed points.
//
//--------------------------------------------------------------------------------------------------

#ifndef vector_h
#define vector_h

//------------------------
//	INCLUDES
//------------------------

#include <concepts>
#include <ostream>
#include <stdexcept>
#include <tuple>
#include <type_traits>

#include <units.h>

#include "angles.h"
#include "coordinate.h"
#include "coordinates_fwd.h"
#include "frameOfReference.h"
#include "point.h"
#include "vector3.h"

inline namespace coordinates
{
	inline namespace coordinateFrames
	{
		template<class Parent, class Transform>
		struct BodyFrame;
	}

	inline namespace traits
	{
		namespace detail
		{
			// A runtime observer carries its own observation. Ordinary vector storage stays unchanged.
			template<class Frame>
			struct vector_data { using type = FrameData; };

			template<class T, class Kind>
			concept look_angle = units::traits::is_angle_unit_v<T> || std::same_as<T, Kind>;

			// Legacy vectors expose metres through vector(), regardless of their internal storage unit.
			template<class V>
			using vector_unit_t = std::tuple_element_t<0, typename vector_traits<V>::tuple_type>;

			// A component must represent a difference on a linear scale. Offset units are points.
			template<class V, class Unit>
			concept linear_vector = is_vector<V> && units::UnitType<vector_unit_t<V>> &&
			                        std::same_as<vector_unit_t<V>, std::tuple_element_t<1, typename vector_traits<V>::tuple_type>> &&
			                        std::same_as<vector_unit_t<V>, std::tuple_element_t<2, typename vector_traits<V>::tuple_type>> &&
			                        units::traits::has_linear_scale_v<vector_unit_t<V>, Unit> && !units::traits::is_affine_unit_v<vector_unit_t<V>> &&
			                        !units::traits::is_affine_unit_v<Unit>;

			// A rotation can produce fractional components even from integral inputs.
			template<class V, class Unit>
			concept convertible_vector = linear_vector<V, Unit> && units::same_dimension<vector_unit_t<V>, Unit> &&
			                             std::floating_point<typename Unit::underlying_type>;

			template<class Frame>
			using axes_datum_t = typename frame_traits<Frame>::datum_type;

			template<class Frame>
			concept earth_axes = std::same_as<Frame, ECEFFrame<axes_datum_t<Frame>>> ||
			                     std::same_as<Frame, ENUFrame<axes_datum_t<Frame>>> ||
			                     std::same_as<Frame, NEDFrame<axes_datum_t<Frame>>>;

			template<class From, class To>
			concept common_earth_axes = earth_axes<From> && earth_axes<To> &&
			    std::same_as<ecef_horizontal_datum_t<axes_datum_t<From>>, ecef_horizontal_datum_t<axes_datum_t<To>>>;

			// Only rotation and scale and their rates act on a free vector. A user datum can be final.
			template<class Datum>
			struct vector_coefficients : horizontal_datum_traits<Datum>
			{
				static constexpr auto epoch() { return Datum::epoch(); }
				static constexpr auto tx() { return 0_m; }
				static constexpr auto ty() { return 0_m; }
				static constexpr auto tz() { return 0_m; }
				static constexpr auto s() { return Datum::s(); }
				static constexpr auto rx() { return Datum::rx(); }
				static constexpr auto ry() { return Datum::ry(); }
				static constexpr auto rz() { return Datum::rz(); }
				static constexpr auto dtx() { return meters_per_year{}; }
				static constexpr auto dty() { return meters_per_year{}; }
				static constexpr auto dtz() { return meters_per_year{}; }
				static constexpr auto ds() { return Datum::ds(); }
				static constexpr auto drx() { return Datum::drx(); }
				static constexpr auto dry() { return Datum::dry(); }
				static constexpr auto drz() { return Datum::drz(); }
			};

			// Follow the same ECEF graph and observation dates, dropping translations on every edge.
			template<class Datum>
			struct vector_ecef_frame : ECEFFrame<vector_coefficients<Datum>>
			{
				using datum_type      = Datum;
				using base_frame_type = vector_ecef_frame<typename horizontal_datum_traits<Datum>::reference_frame>;
			};

			template<class Frame>
			using vector_ecef = vector_ecef_frame<ecef_horizontal_datum_t<axes_datum_t<Frame>>>;

			// Only strip fixed mounts. A custom child can supply its own conversion policy.
			template<class Frame>
			struct unmounted { using type = Frame; };

			template<class Parent, class Transform>
			struct unmounted<BodyFrame<Parent, Transform>> : unmounted<Parent> {};

			template<class Frame>
			concept mounted = !std::same_as<Frame, typename unmounted<Frame>::type>;

			// Height changes the position of a tangent plane, never the orientation of its axes.
			[[nodiscard]] constexpr bool sameAxes(const FrameData& a, const FrameData& b)
			{
				return std::get<0>(a.origin).raw() == std::get<0>(b.origin).raw() &&
				       std::get<1>(a.origin).raw() == std::get<1>(b.origin).raw();
			}
		}    // namespace detail
	}    // namespace traits

	namespace dispatchers
	{
		// Distinguish free vectors from points before introducing a large Earth-radius translation.
		template<class From, class To>
		[[nodiscard]] constexpr CartesianTuple rotateVector(const CartesianTuple& v, const FrameData& from, const FrameData& to)
		{
			// Stop at a shared parent. The same mount at a different anchor still needs a basis change.
			if constexpr (std::same_as<From, To>)
				if (from == to)
					return v;

			if constexpr (traits::detail::earth_axes<From> && traits::detail::earth_axes<To>)
			{
				if constexpr (traits::detail::common_earth_axes<From, To> && traits::is_local_frame<From> && traits::is_local_frame<To>)
				{
					if (traits::detail::sameAxes(from, to))
					{
						using Datum = typename From::datum_type;
						if constexpr (std::same_as<From, NEDFrame<Datum>> == std::same_as<To, NEDFrame<typename To::datum_type>>)
							return v;
						else
							return NEDFrame<Datum>::convertToBaseFrame(v, from);
					}
				}

				auto xyz = v;
				if constexpr (traits::is_local_frame<From>)
					xyz = From::rotateToECEF(v, from);
				if constexpr (!traits::detail::common_earth_axes<From, To>)
					xyz = convert<traits::detail::vector_ecef<From>, traits::detail::vector_ecef<To>>(xyz, from, to);
				if constexpr (traits::is_local_frame<To>)
					return To::rotateFromECEF(xyz, to);
				return xyz;
			}
			else if constexpr (traits::detail::mounted<From> &&
			                   (!traits::detail::mounted<To> || traits::detail::depth<From>::value >= traits::detail::depth<To>::value))
			{
				using Parent = typename frame_traits<From>::base_frame_type;
				return rotateVector<Parent, To>(From::rotateToBaseFrame(v), from, to);
			}
			else if constexpr (traits::detail::mounted<To>)
			{
				using Parent = typename frame_traits<To>::base_frame_type;
				return To::rotateFromBaseFrame(rotateVector<From, Parent>(v, from, to));
			}
			else
			{
				// The graph resolves differing local origins, including those inherited by a mount.
				// Subtract the transformed zero to remove the translation on a generic affine path.
				return convert<From, To>(v, from, to) - convert<From, To>(CartesianTuple{}, from, to);
			}
		}
	}    // namespace dispatchers

	//	----------------------------------------------------------------------------
	//	CLASS		Vector
	//  ----------------------------------------------------------------------------
	///	@brief		A directed quantity expressed in a coordinate frame: the frame-tagged geometric vector.
	///	@details	Composes `Vector3<Unit>` (the unit-typed algebra + opt-in Eigen interop) with a frame
	///				tag and frame data (origin + date). A frame change applies only the linear part of
	///				the transformation. Satisfies the `is_vector` concept and interoperates with the frame graph.
	///	@tparam		Frame	the frame of reference the vector is expressed in.
	///	@tparam		Unit	the component quantity type (defaults to `meters<>`).
	//  ----------------------------------------------------------------------------
	template<class Frame, class Unit = units::length::meters<>>
	class Vector
	{
		template<class, class> friend class Vector;
		static constexpr bool tracksOrigin = units::same_dimension<Unit, units::velocity::meters_per_second<>>;

	public:
		//////////////////////////////////////////////////////////////////////////
		//		PUBLIC TYPES
		//////////////////////////////////////////////////////////////////////////

		using reference_frame = Frame;
		using tuple_type      = std::tuple<Unit, Unit, Unit>;
		using frame_data_type = typename traits::detail::vector_data<Frame>::type;
		using datum_type      = typename traits::frame_traits<Frame>::datum_type;
		using unit_type       = Unit;
		using storage_type    = Vector3<Unit>;
		using vector_tag      = std::true_type;    ///< marks this a vector (not a point) for the `is_vector` concept

		//////////////////////////////////////////////////////////////////////////
		//		CONSTRUCTORS
		//////////////////////////////////////////////////////////////////////////

		/// The zero vector at the datum epoch.
		constexpr Vector()
		    : m_vector{}
		    , m_frameData(datum_type::epoch())
		{
		}

		/// From three components at the datum epoch.
		constexpr Vector(Unit x, Unit y, Unit z)
		    : m_vector(x, y, z)
		    , m_frameData(datum_type::epoch())
		{
		}

		/// From a `Vector3` at the datum epoch.
		constexpr explicit Vector(const storage_type& v)
		    : m_vector(v)
		    , m_frameData(datum_type::epoch())
		{
		}

		/// A local velocity inherits its site's observation date. Other quantities keep the datum epoch.
		template<traits::is_point OriginPoint>
		    requires(traits::is_local_frame<Frame>)
		constexpr Vector(Unit x, Unit y, Unit z, const OriginPoint& origin)
		    : Vector(x, y, z, origin, tracksOrigin ? origin.frameData().date : datum_type::epoch())
		{
		}

		/// From components anchored to a geodetic origin at an explicit observation date.
		template<traits::is_point OriginPoint>
		    requires(traits::is_local_frame<Frame>)
		constexpr Vector(Unit x, Unit y, Unit z, const OriginPoint& origin, years<> dateOfObservation)
		    : m_vector(x, y, z)
		    , m_frameData(PositionGeodetic<datum_type>(origin).point(), dateOfObservation)
		{
			if constexpr (tracksOrigin)
				m_hasOrigin = true;
		}

		/// A one-metre ENU direction at the origin's observation date. Azimuth increases clockwise from north.
		/// Elevation is positive above the local horizon. Angles may have independent units.
		template<class Azimuth, class Elevation, class Datum, template<class> class AngleUnits, template<class> class HeightUnits>
		    requires(traits::detail::look_angle<Azimuth, angles::Azimuth> && traits::detail::look_angle<Elevation, angles::Elevation> &&
		             (std::same_as<Frame, ENUFrame<Datum>> || std::same_as<Frame, ENUFrame<ecef_horizontal_datum_t<Datum>>>) &&
		             units::Length<Unit> && std::floating_point<typename Unit::underlying_type>)
		[[nodiscard]] static Vector fromAER(Azimuth azimuth, Elevation elevation, const PositionGeodetic<Datum, AngleUnits, HeightUnits>& origin)
		{
			// Use the graph's mixed-unit conversion boundary for the two independent origin angles.
			const FrameData data(dispatchers::sphericalComponents(origin.point()), origin.date());
			const SphericalTuple look(angles::Azimuth(azimuth).to<degrees<>>(), angles::Elevation(elevation).to<degrees<>>(), meters<>(1));
			const auto enu = convert<AERFrame<datum_type>, Frame>(look, data);
			Vector result(enu.x(), enu.y(), enu.z());
			result.setFrameData(data);
			return result;
		}

		/// Preserve the anchor and date through changes of units or axes on one horizontal datum.
		/// This also keeps the local origin available on a round trip through ECEF.
		template<class V>
		    requires(!std::same_as<V, Vector> && traits::detail::convertible_vector<V, Unit>)
		constexpr Vector(const V& other)
		    : Vector()
		{
			using SourceFrame = typename traits::vector_traits<V>::reference_frame;
			using SourceAxes = typename traits::detail::unmounted<SourceFrame>::type;
			using TargetAxes = typename traits::detail::unmounted<Frame>::type;
			if constexpr (std::same_as<SourceFrame, Frame> || traits::detail::common_earth_axes<SourceAxes, TargetAxes> ||
			              (traits::detail::usesLocalOrigin<SourceFrame>() && traits::detail::usesLocalOrigin<Frame>() &&
			               std::same_as<traits::detail::axes_datum_t<SourceFrame>, datum_type>))
			{
				m_frameData = other.frameData();
				if constexpr (tracksOrigin && requires { other.hasOrigin(); })
					m_hasOrigin = other.hasOrigin();
			}
			*this = other;
		}

		//////////////////////////////////////////////////////////////////////////
		//		FRAME CONVERSION (no translation)
		//////////////////////////////////////////////////////////////////////////

		/// Express the source vector in this frame, preserving the destination anchor and observation date.
		template<class V>
		    requires(!std::same_as<V, Vector> && traits::detail::convertible_vector<V, Unit>)
		constexpr Vector& operator=(const V& other)
		{
			using SourceFrame = typename traits::vector_traits<V>::reference_frame;
			const auto v      = other.vector();
			if constexpr (std::same_as<SourceFrame, Frame>)
			{
				if (sameBasis(other.frameData()))
				{
					m_vector = storage_type(std::get<0>(v), std::get<1>(v), std::get<2>(v));
					return *this;
				}
			}

			// Keep the source scale through the metre proxy. Restoring the source unit lets ordinary
			// quantity conversion apply the scale exactly once, after rotation.
			using Source = units::traits::replace_underlying_t<traits::detail::vector_unit_t<V>, double>;
			using meters = units::length::meters<>;
			const CartesianTuple components(meters(std::get<0>(v).raw()), meters(std::get<1>(v).raw()), meters(std::get<2>(v).raw()));
			const auto rotated = dispatchers::rotateVector<SourceFrame, Frame>(components, other.frameData(), m_frameData);
			m_vector           = storage_type(Source(rotated.x().raw()), Source(rotated.y().raw()), Source(rotated.z().raw()));
			return *this;
		}

		//////////////////////////////////////////////////////////////////////////
		//		VECTOR INTERFACE (satisfies the `is_vector` concept)
		//////////////////////////////////////////////////////////////////////////

		[[nodiscard]] constexpr tuple_type vector() const { return m_vector.tuple(); }
		constexpr void                     setVector(const tuple_type& v) { m_vector = storage_type(v); }

		template<class... Args>
		    requires(sizeof...(Args) == 3)
		constexpr void setVector(Args... args) { m_vector = storage_type(std::move(args)...); }

		[[nodiscard]] constexpr frame_data_type frameData() const { return m_frameData; }
		constexpr void setFrameData(const frame_data_type& frameData)
		{
			m_frameData = frameData;
			if constexpr (tracksOrigin)
				m_hasOrigin = true;
		}

		/// An explicit local velocity anchor survives a change of units or a round trip through ECEF.
		[[nodiscard]] constexpr bool hasOrigin() const requires(tracksOrigin) { return m_hasOrigin; }

		/// Date of observation.
		[[nodiscard]] constexpr years<> date() const { return m_frameData.date; }

		//////////////////////////////////////////////////////////////////////////
		//		ALGEBRA (forwarded to the storage vector)
		//////////////////////////////////////////////////////////////////////////

		[[nodiscard]] constexpr Unit                        magnitude() const { return m_vector.magnitude(); }
		[[nodiscard]] constexpr typename storage_type::scalar_type magnitudeSquared() const { return m_vector.magnitudeSquared(); }
		[[nodiscard]] constexpr bool                        isNull() const { return m_vector.isNull(); }

		/// Both products carry the product dimension of the operands.
		template<class V>
		    requires(traits::detail::linear_vector<V, Unit> && std::same_as<typename traits::vector_traits<V>::reference_frame, Frame>)
		[[nodiscard]] constexpr auto dot(const V& other) const
		{
			return m_vector.dot(productOperand(other));
		}

		template<class V>
		    requires(traits::detail::linear_vector<V, Unit> && std::same_as<typename traits::vector_traits<V>::reference_frame, Frame>)
		[[nodiscard]] constexpr auto cross(const V& other) const
		{
			const auto c = m_vector.cross(productOperand(other));
			Vector<Frame, typename decltype(c)::unit_type> result(c.x(), c.y(), c.z());
			result.setFrameData(m_frameData);
			// Crossing with a dimensionless direction cannot supply a missing velocity anchor.
			if constexpr (decltype(result)::tracksOrigin)
			{
				if constexpr (tracksOrigin)
					result.m_hasOrigin = m_hasOrigin;
				else if constexpr (requires { other.hasOrigin(); })
					result.m_hasOrigin = other.hasOrigin();
			}
			return result;
		}

		constexpr Vector& operator+=(const Vector& v)
		{
			requireCompatibleFrame(v);
			m_vector += v.m_vector;
			return *this;
		}
		constexpr Vector& operator-=(const Vector& v)
		{
			requireCompatibleFrame(v);
			m_vector -= v.m_vector;
			return *this;
		}
		constexpr Vector& operator*=(units::dimensionless<> factor)
		{
			m_vector *= factor;
			return *this;
		}
		constexpr Vector& operator/=(units::dimensionless<> divisor)
		{
			m_vector /= divisor;
			return *this;
		}

		[[nodiscard]] constexpr auto tangentialVelocity(const auto& offset) const
		    requires requires { traits::detail::call_tangentialVelocity(*this, offset); }
		{ return traits::detail::call_tangentialVelocity(*this, offset); }

		[[nodiscard]] constexpr auto coriolisAcceleration(const auto& velocity) const
		    requires requires { traits::detail::call_coriolisAcceleration(*this, velocity); }
		{ return traits::detail::call_coriolisAcceleration(*this, velocity); }

		[[nodiscard]] constexpr auto centrifugalAcceleration(const auto& offset) const
		    requires requires { traits::detail::call_centrifugalAcceleration(*this, offset); }
		{ return traits::detail::call_centrifugalAcceleration(*this, offset); }

		/// Axis names come from the frame. Keep the component's unit and representation.
		[[nodiscard]] constexpr Unit x() const requires (traits::is_cartesian_frame<Frame> && !traits::is_local_frame<Frame>) { return m_vector.x(); }
		[[nodiscard]] constexpr Unit y() const requires (traits::is_cartesian_frame<Frame> && !traits::is_local_frame<Frame>) { return m_vector.y(); }
		[[nodiscard]] constexpr Unit z() const requires (traits::is_cartesian_frame<Frame> && !traits::is_local_frame<Frame>) { return m_vector.z(); }

		[[nodiscard]] constexpr Unit east() const requires std::same_as<Frame, ENUFrame<datum_type>> { return m_vector.x(); }
		[[nodiscard]] constexpr Unit north() const requires std::same_as<Frame, ENUFrame<datum_type>> { return m_vector.y(); }
		[[nodiscard]] constexpr Unit up() const requires std::same_as<Frame, ENUFrame<datum_type>> { return m_vector.z(); }

		[[nodiscard]] constexpr Unit north() const requires std::same_as<Frame, NEDFrame<datum_type>> { return m_vector.x(); }
		[[nodiscard]] constexpr Unit east() const requires std::same_as<Frame, NEDFrame<datum_type>> { return m_vector.y(); }
		[[nodiscard]] constexpr Unit down() const requires std::same_as<Frame, NEDFrame<datum_type>> { return m_vector.z(); }

		/// The underlying frame-agnostic algebra vector (for direct `Vector3` use, incl. Eigen interop).
		[[nodiscard]] constexpr const storage_type& components() const { return m_vector; }

		/// Streams as `(x, y, z)`.
		friend std::ostream& operator<<(std::ostream& os, const Vector& v) { return os << v.m_vector; }

	private:
		[[nodiscard]] constexpr bool sameBasis(const frame_data_type& other) const
		{
			if constexpr (!std::same_as<frame_data_type, FrameData>)
			{
				requireSameFrameData(m_frameData, other, "Vector observation mismatch");
				return true;
			}
			else if constexpr (!traits::detail::usesLocalOrigin<Frame>())
				return true;
			else if constexpr (traits::detail::earth_axes<Frame>)
				return traits::detail::sameAxes(other, m_frameData);
			else
				return other == m_frameData;
		}

		template<class V>
		constexpr void requireCompatibleFrame(const V& other) const
		{
			if constexpr (traits::detail::usesLocalOrigin<Frame>() || !std::same_as<frame_data_type, FrameData>)
				requireSameFrameData(m_frameData, other.frameData(), "Vector frame mismatch");
			if constexpr (tracksOrigin && traits::detail::usesLocalOrigin<Frame>() && requires { other.hasOrigin(); })
				if (m_hasOrigin != other.hasOrigin())
					throw std::logic_error("Cannot combine anchored and unanchored local velocities");
		}

		template<class V>
		[[nodiscard]] constexpr auto productOperand(const V& other) const
		{
			requireCompatibleFrame(other);
			using Other = traits::detail::vector_unit_t<V>;
			// Preserve the left operand's squared unit for like dimensions.
			using Operand = std::conditional_t<units::same_dimension<Unit, Other>, storage_type, Vector3<Other>>;
			const auto [x, y, z] = other.vector();
			return Operand(x, y, z);
		}

		storage_type    m_vector;       ///< the frame-agnostic component algebra
		frame_data_type m_frameData;    ///< origin (for a local frame) + observation date

		// Zero latitude, longitude and height are valid even at the datum epoch.
		struct NoOrigin {};
#if __has_cpp_attribute(msvc::no_unique_address)
		[[msvc::no_unique_address]]
#else
		[[no_unique_address]]
#endif
		std::conditional_t<tracksOrigin, bool, NoOrigin> m_hasOrigin{};
	};

	//======================================================
	//	FREE OPERATORS
	//======================================================

	/// The position supplies the frame and the result's storage units.
	template<traits::is_cartesian_frame Frame, class Tuple, class Data, units::Length Unit>
	[[nodiscard]] constexpr auto operator+(Coordinate<Frame, Tuple, Data> point, const Vector<Frame, Unit>& delta)
	{
		return point += delta;
	}

	template<traits::is_cartesian_frame Frame, class Tuple, class Data, units::Length Unit>
	[[nodiscard]] constexpr auto operator-(Coordinate<Frame, Tuple, Data> point, const Vector<Frame, Unit>& delta)
	{
		return point -= delta;
	}

	/// The sum of two same-frame vectors.
	template<class Frame, class Unit>
	[[nodiscard]] constexpr Vector<Frame, Unit> operator+(Vector<Frame, Unit> lhs, const Vector<Frame, Unit>& rhs)
	{
		return lhs += rhs;
	}

	/// The difference of two same-frame vectors.
	template<class Frame, class Unit>
	[[nodiscard]] constexpr Vector<Frame, Unit> operator-(Vector<Frame, Unit> lhs, const Vector<Frame, Unit>& rhs)
	{
		return lhs -= rhs;
	}

	/// A vector scaled by a dimensionless factor.
	template<class Frame, class Unit>
	[[nodiscard]] constexpr Vector<Frame, Unit> operator*(Vector<Frame, Unit> v, units::dimensionless<> factor)
	{
		return v *= factor;
	}

	/// A vector scaled by a dimensionless factor.
	template<class Frame, class Unit>
	[[nodiscard]] constexpr Vector<Frame, Unit> operator*(units::dimensionless<> factor, Vector<Frame, Unit> v)
	{
		return v *= factor;
	}

	/// A vector divided by a dimensionless divisor.
	template<class Frame, class Unit>
	[[nodiscard]] constexpr Vector<Frame, Unit> operator/(Vector<Frame, Unit> v, units::dimensionless<> divisor)
	{
		return v /= divisor;
	}
}    // namespace coordinates

#endif    // vector_h
