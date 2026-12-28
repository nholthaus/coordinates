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

#ifndef shiftGrid_h
#define shiftGrid_h

#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <type_traits>

#include <units/angle.h>

inline namespace coordinates
{
	/// Geometry of a regular, closed grid of angular nodes. Row zero is south, column
	/// zero is west. Use the grid's longitude convention explicitly, including at the seam.
	class QuadraticGrid
	{
		using Angle = units::angle::degrees<>;

	public:
		/// Counts include both endpoints. The caller owns the samples.
		constexpr QuadraticGrid(Angle south, Angle west, Angle dlat, Angle dlon, std::size_t rows, std::size_t cols)
		    : m_latitude(south, dlat, rows)
		    , m_longitude(west, dlon, cols)
		{
			if (rows > (std::numeric_limits<std::size_t>::max)() / cols)
				throw std::invalid_argument("Grid dimensions overflow the node count");
		}

		/// Read nine samples in row-major order. The callback supplies scalar values
		/// or quantities in one unit and handles missing samples. Its exceptions propagate.
		/// Interpolate each row first, then along the meridian. No extrapolation or wrapping.
		template<class Sample>
		[[nodiscard]] constexpr auto interpolate(Angle latitude, Angle longitude, Sample&& sample) const
		{
			const auto y      = m_latitude.window(latitude);
			const auto x      = m_longitude.window(longitude);
			const auto south  = interpolateRow(sample, y.first, x);
			const auto middle = interpolateRow(sample, y.first + 1, x);
			const auto north  = interpolateRow(sample, y.first + 2, x);
			return quadratic(y.offset, south, middle, north);
		}

	private:
		struct Window
		{
			std::size_t first;
			double      offset;
		};

		// Some C++23 standard libraries still lack constexpr std::isfinite.
		[[nodiscard]] static constexpr bool isFinite(double value)
		{
			constexpr double limit = (std::numeric_limits<double>::max)();
			return value >= -limit && value <= limit;
		}

		struct Axis
		{
			double      origin, step, end;
			std::size_t count;

			constexpr Axis(Angle start, Angle increment, std::size_t nodes)
			    : origin(start.raw())
			    , step(increment.raw())
			    , count(nodes)
			{
				if (count < 3 || !isFinite(origin) || !isFinite(step) || step <= 0.0)
					throw std::invalid_argument("Expected at least three finite grid nodes and a positive increment");
				end              = origin + step * static_cast<double>(count - 1);
				const auto scale = (std::max)(-origin, end);
				if (!isFinite(end) || step < scale * std::numeric_limits<double>::epsilon() || end <= origin + step * static_cast<double>(count - 2))
					throw std::invalid_argument("Grid spacing cannot distinguish adjacent nodes");
			}

			[[nodiscard]] constexpr Window window(Angle coordinate) const
			{
				const double value = coordinate.raw();
				if (!isFinite(value))
					throw std::invalid_argument("Expected a finite grid coordinate");
				if (value < origin || value > end)
					throw std::out_of_range("Coordinate outside grid");

				// Select the nearest node, resolving half steps to the north or east.
				// Clamp the stencil, not the query: edge nodes have offsets 0 and 2.
				const double distance = value - origin;
				const double index    = distance / step;
				if (!isFinite(index))
					throw std::overflow_error("Grid index overflow");
				const auto lower   = static_cast<std::size_t>(index);
				const auto nearest = lower + (index - static_cast<double>(lower) >= 0.5 ? 1u : 0u);
				const auto first   = std::clamp(nearest, std::size_t{1}, count - 2) - 1;
				if (value == origin + step * static_cast<double>(nearest))
					return {first, static_cast<double>(nearest - first)};
				return {first, (distance - step * static_cast<double>(first)) / step};
			}
		};

		// Subtract scalar raster samples only after promotion, including descending
		// unsigned values. Leave physical quantities in their supplied units.
		template<class T>
		[[nodiscard]] static constexpr auto promote(T value)
		{
			if constexpr (std::is_integral_v<T> || std::is_same_v<T, float>)
				return static_cast<double>(value);
			else
				return value;
		}

		template<class Sample>
		[[nodiscard]] static constexpr auto interpolateRow(Sample& sample, std::size_t index, Window x)
		{
			const auto left   = promote(sample(index, x.first));
			const auto middle = promote(sample(index, x.first + 1));
			const auto right  = promote(sample(index, x.first + 2));
			return quadratic(x.offset, left, middle, right);
		}

		// Newton's forward differences for three equally spaced samples at 0, 1 and 2.
		template<class T>
		[[nodiscard]] static constexpr auto quadratic(double x, const T& a, const T& b, const T& c) -> decltype(a + (b - a) * x)
		{
			if (x == 0.0)
				return a;
			if (x == 1.0)
				return b;
			if (x == 2.0)
				return c;
			const auto first = b - a;
			return a + first * x + ((c - b) - first) * (0.5 * x * (x - 1.0));
		}

		Axis m_latitude, m_longitude;
	};
}    // namespace coordinates

#endif    // shiftGrid_h
