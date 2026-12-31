// SPDX-License-Identifier: MIT
#pragma once

#include <units/length.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

inline namespace coordinates
{
	inline namespace topography
	{
		/// Fractional column and row indices. Integer coordinates are sample centres.
		struct ContourSegment
		{
			struct Point
			{
				double x, y;
			};
			units::meters<> level;
			Point           a, b;
		};

		/// A regular raster with heights supplied by sample(column, row).
		/// The grid stores the callable by value. A nonfinite height marks a missing post.
		template<class Sample>
		    requires std::is_invocable_r_v<units::meters<>, const Sample&, int, int>
		class ElevationGrid
		{
		public:
			constexpr ElevationGrid(int width, int height, Sample sample)
			    : m_width(width), m_height(height), m_sample(std::move(sample))
			{
				if (width < 2 || height < 2)
					throw std::invalid_argument("Contours require at least two columns and two rows");
			}

			[[nodiscard]] constexpr int width() const { return m_width; }
			[[nodiscard]] constexpr int height() const { return m_height; }

			/// Emit segments at multiples of interval in the source's height reference.
			/// Read each sample once. Skip cells touching missing posts.
			template<class Emit>
			void contours(units::meters<> interval, Emit&& emit) const
			{
				const double step = interval.raw();
				if (!(step > 0) || !std::isfinite(step))
					throw std::invalid_argument("Contour interval must be finite and positive");

				std::vector<double> above(m_width), below(m_width);
				for (int y = 0; y < m_height; ++y)
				{
					for (int x = 0; x < m_width; ++x)
					{
						const double height = units::meters<>(m_sample(x, y)).raw();
						if (!std::isfinite(height))
						{
							below[x] = height;
							continue;
						}
						// A measured 0.3 and the level 3 * 0.1 can differ by one rounding unit.
						// Resolve ties once per post so all adjoining cells use the same height.
						const double level = std::round(height / step) * step;
						const double tolerance = std::numeric_limits<double>::epsilon() * std::abs(height);
						below[x] = std::abs(height - level) <= tolerance ? level : height;
					}
					if (y > 0)
						for (int x = 1; x < m_width; ++x)
							cell(x - 1, y - 1, above[x - 1], above[x], below[x - 1], below[x], step, emit);
					above.swap(below);
				}
			}

		private:
			int                          m_width, m_height;
			[[no_unique_address]] Sample m_sample;

			// Marching squares. Interpolate each shared edge in the same direction in both cells.
			static void cell(double x, double y, double nw, double ne, double sw, double se, double step, auto& emit)
			{
				if (!std::isfinite(nw) || !std::isfinite(ne) || !std::isfinite(sw) || !std::isfinite(se))
					return;
				const auto [low, high] = std::minmax({nw, ne, sw, se});
				if (low == high)
					return;

				// Include one candidate on either side to tolerate rounding in the quotient.
				// The half-open height interval (low, high] assigns exact hits to the high side.
				const double first = std::floor(low / step), last = std::ceil(high / step);
				if (first <= -0x1p53 || last >= 0x1p53)
					throw std::range_error("Contour interval is too small for this height range");
				for (double i = first; i <= last; ++i)
				{
					const double z = i * step;
					if (z <= low || z > high)
						continue;
					ContourSegment::Point p[4];
					int                    n = 0;
					if ((nw < z) != (ne < z))
						p[n++] = {x + (z - nw) / (ne - nw), y};
					if ((ne < z) != (se < z))
						p[n++] = {x + 1, y + (z - ne) / (se - ne)};
					if ((sw < z) != (se < z))
						p[n++] = {x + (z - sw) / (se - sw), y + 1};
					if ((nw < z) != (sw < z))
						p[n++] = {x, y + (z - nw) / (sw - nw)};

					const auto line = [&](int a, int b)
					{
						if (p[a].x != p[b].x || p[a].y != p[b].y)
							emit(ContourSegment{units::meters<>(z), p[a], p[b]});
					};
					if (n == 2)
						line(0, 1);
					else if (n == 4)
					{
						// The bilinear saddle decides which diagonal is connected.
						// At the saddle level the two contours cross exactly.
						const double q = (nw - z) * (se - z) - (ne - z) * (sw - z);
						if (q > 0)
						{
							line(0, 1);
							line(2, 3);
						}
						else if (q < 0)
						{
							line(0, 3);
							line(1, 2);
						}
						else
						{
							line(0, 2);
							line(1, 3);
						}
					}
				}
			}
		};
	}    // namespace topography
}    // namespace coordinates
