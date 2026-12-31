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
// The per-frame axis table for the `Coordinate<Frame, Tuple>` collapse. A single `Coordinate` template holds
// every position's shared behaviour once; what differs per frame is only the NAMES and RETURN TYPES of the
// three axis accessors -- `x/y/z` for ECEF, `latitude/longitude/altitude` for a geodetic point,
// `azimuth/elevation/range` for AER, and so on. `frame_axes<Frame>` encodes that difference: for each axis it
// names the accessor's return type (which is NOT always the raw stored unit -- a geodetic altitude returns the
// datum's `heights::kind_for<Datum>`, an AER azimuth returns `angles::Azimuth`), and it flags whether the frame
// is local (carries an origin). The accessor NAMES are supplied by the frame-constrained accessor free
// functions that consume this trait; the trait carries the types and the local-ness that cannot be spelled as
// a plain unit. `Coordinate` reads `frame_axes<Frame>` for its accessors and `is_local` for its converting
// constructor branch.
//
//--------------------------------------------------------------------------------------------------

#ifndef frameAxes_h
#define frameAxes_h

//------------------------
//	INCLUDES
//------------------------

#include <concepts>
#include <cstddef>

#include <units.h>

#include "angles.h"
#include "frameOfReference.h"
#include "heights.h"
#include "ranges.h"

inline namespace coordinates
{
	using namespace units;

	inline namespace traits
	{
		//	----------------------------------------------------------------------------
		//	frame_axes<Frame>
		//  ----------------------------------------------------------------------------
		///	@brief		The axis return-type table + local-ness for a frame of reference.
		///	@details	The primary template is undefined; every frame that a `Coordinate` can name specializes
		///				it. Each specialization provides `component<I>` -- the return type of axis `I`'s accessor
		///				(0/1/2) -- and `is_local` (does the frame carry an origin). `T` is the underlying scalar.
		///	@tparam		Frame	the frame of reference.
		///	@tparam		T		the underlying arithmetic type (defaults to `double`).
		//  ----------------------------------------------------------------------------
		template<class Frame, typename T = double>
		struct frame_axes;

		/// Cartesian frames share a canonical length. A position's accessors retain its storage unit.
		template<class Frame, typename T>
		    requires is_cartesian_frame<Frame>
		struct frame_axes<Frame, T>
		{
			static constexpr bool is_local = is_local_frame<Frame>;

			template<std::size_t I>
			using component = units::length::meters<T>;
		};

		/// The conversion edge and the accessor must assign exactly the same meaning to each slot.
		template<class Frame, typename T>
		    requires requires { typename Frame::axes::components; }
		struct frame_axes<Frame, T>
		{
			static constexpr bool is_local = is_local_frame<Frame>;

			template<std::size_t I>
			using component = std::tuple_element_t<I, typename Frame::axes::components>;
		};

		//	----------------------------------------------------------------------------
		//	convert_fast_path<From, To>
		//  ----------------------------------------------------------------------------
		/// Specialize for a direct conversion between two local frames at the same origin.
		/// A specialization supplies has_shortcut and apply(sourceTuple).
		template<class From, class To>
		struct convert_fast_path
		{
			static constexpr bool has_shortcut = false;
		};

		/// Keep the original shortcut interface. The graph already takes the shortest path through
		/// ENU or NED when both origins agree, so the frame edges own all axis and angle calculations.
		template<class From, class To>
		    requires(!std::same_as<From, To> &&
		             (std::same_as<From, ENUFrame<typename From::datum_type>> || std::same_as<From, NEDFrame<typename From::datum_type>>) &&
		             (std::same_as<To, ENUFrame<typename From::datum_type>> || std::same_as<To, NEDFrame<typename From::datum_type>> ||
		              std::same_as<To, AERFrame<typename From::datum_type>>))
		struct convert_fast_path<From, To>
		{
			static constexpr bool has_shortcut = true;
			static constexpr typename To::tuple_type apply(const CartesianTuple& point) noexcept
			{
				using Common = typename least_common_ancestor<From, To>::type;
				constexpr FrameData origin{};
				return dispatchers::convertVia<From, Common, To>(point, origin, origin);
			}
		};
	}    // namespace traits
}    // namespace coordinates

#endif    // frameAxes_h
