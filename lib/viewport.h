// SPDX-License-Identifier: MIT
#pragma once

#include "mapprojection.h"
#include "pixel.h"

inline namespace coordinates
{
	template<class Projection>
	concept MapProjection = requires(const Projection& projection, const typename Projection::Point& point, degrees<> lat, degrees<> lon) {
		{ projection.project(lat, lon) } -> std::same_as<typename Projection::Point>;
		{ point.easting() } -> std::same_as<meters<>>;
		{ point.northing() } -> std::same_as<meters<>>;
		projection.unproject(point);
		projection.unproject(point.easting(), point.northing());
	};

	namespace cartography
	{
		struct Bounds
		{
			double        left, bottom, right, top;
			static Bounds through(const MapProjection auto& projection, const auto& a, const auto& b)
			{
				(void) projection.unproject(a);
				(void) projection.unproject(b);
				Bounds box{a.easting().value(), a.northing().value(), a.easting().value(), a.northing().value()};
				box.include({b.easting().value(), b.northing().value()});
				return box;
			}
			static Bounds fitted(Bounds b)
			{
				if (!(b.right > b.left || b.top > b.bottom))
					throw std::invalid_argument("A single point needs explicit map bounds");
				// Give horizontal and vertical tracks a nonzero clipping window.
				if (b.left == b.right)
				{
					b.left -= (b.top - b.bottom) / 2;
					b.right += (b.top - b.bottom) / 2;
				}
				if (b.bottom == b.top)
				{
					b.bottom -= (b.right - b.left) / 2;
					b.top += (b.right - b.left) / 2;
				}
				return b;
			}
			void include(Offset p)
			{
				left   = std::min(left, p.east);
				right  = std::max(right, p.east);
				bottom = std::min(bottom, p.north);
				top    = std::max(top, p.north);
			}
			bool contains(Offset p) const
			{
				return p.east >= left && p.east <= right && p.north >= bottom && p.north <= top;
			}
			// Liang-Barsky clipping keeps out-of-view overlays out of the margins.
			bool clip(Offset& a, Offset& b) const
			{
				double lo = 0, hi = 1;
				auto   test = [&](double p, double q)
				{
					if (p == 0)
						return q >= 0;
					if (p < 0)
						lo = std::max(lo, q / p);
					else
						hi = std::min(hi, q / p);
					return lo <= hi;
				};
				double dx = b.east - a.east, dy = b.north - a.north;
				if (!test(-dx, a.east - left) || !test(dx, right - a.east) || !test(-dy, a.north - bottom) || !test(dy, top - a.north))
					return false;
				b = {a.east + hi * dx, a.north + hi * dy};
				a = {a.east + lo * dx, a.north + lo * dy};
				return true;
			}
		};
		/// Floating coordinates stay north-up until the raster or SVG boundary.
		struct Page
		{
			double width, height, scale, x, y;
			Page(Bounds b, int columns, int rows)
			    : Page(b, static_cast<double>(columns) - 1, static_cast<double>(rows) - 1, 0)
			{
			}
			Page(Bounds b, double w, double h, double margin)
			    : width(w)
			    , height(h)
			{
				if (!(std::isfinite(w) && std::isfinite(h) && w > 2 * margin && h > 2 * margin))
					throw std::invalid_argument("Invalid map size");
				scale = std::min((w - 2 * margin) / (b.right - b.left), (h - 2 * margin) / (b.top - b.bottom));
				x     = (w - scale * (b.right + b.left)) / 2;
				y     = (h - scale * (b.top + b.bottom)) / 2;
			}
			[[nodiscard]] double easting(int column) const
			{
				return (column - x) / scale;
			}
			[[nodiscard]] double northing(int row) const
			{
				return (height - row - y) / scale;
			}
			Offset operator()(Offset p) const
			{
				return {x + p.east * scale, y + p.north * scale};
			}
			Pixel pixel(Offset p) const
			{
				auto [u, v] = (*this)(p);
				return {static_cast<int>(std::lround(height - v)), static_cast<int>(std::lround(u))};
			}
		};
	}    // namespace cartography

	/// A snapshot of a fitted map. The first and last pixel centres are the edges
	/// of the page. A single scale preserves shape when the raster is wider or taller.
	template<MapProjection Projection>
	class Viewport
	{
		template<class>
		friend class Map;

		Viewport(const Projection& projection, cartography::Bounds bounds, int width, int height)
		    : m_projection(projection)
		    , m_bounds(bounds)
		    , m_page(bounds, width, height)
		{
		}

		[[nodiscard]] Pixel pixel(const typename Projection::Point& point) const
		{
			const cartography::Offset p{point.easting().value(), point.northing().value()};
			if (!m_bounds.contains(p))
				throw std::out_of_range("Location outside map bounds");
			return m_page.pixel(p);
		}

	public:
		Viewport(const Projection& projection, const typename Projection::Point& a, const typename Projection::Point& b, int width, int height)
		    : Viewport(projection, cartography::Bounds::fitted(cartography::Bounds::through(projection, a, b)), width, height)
		{
		}

		[[nodiscard]] Pixel project(angles::Latitude latitude, angles::Longitude longitude) const
		{
			return pixel(m_projection.project(latitude.to<degrees<>>(), longitude.to<degrees<>>()));
		}
		template<class Location>
		    requires requires(const Projection& p, const Location& point) { p.project(point); }
		[[nodiscard]] Pixel project(const Location& location) const
		{
			return pixel(m_projection.project(location));
		}

		/// Invert the pixel centre. At a rounded map edge, use the nearest point
		/// on the boundary. Pixels beyond that edge belong to the margin.
		[[nodiscard]] auto unproject(Pixel address) const
		{
			const auto nw = m_page.pixel({m_bounds.left, m_bounds.top});
			const auto se = m_page.pixel({m_bounds.right, m_bounds.bottom});
			if (address.row < nw.row || address.row > se.row || address.column < nw.column || address.column > se.column)
				throw std::out_of_range("Pixel outside map bounds");
			const auto x = std::clamp(m_page.easting(address.column), m_bounds.left, m_bounds.right);
			const auto y = std::clamp(m_page.northing(address.row), m_bounds.bottom, m_bounds.top);
			return m_projection.unproject(meters<>(x), meters<>(y));
		}

	private:
		Projection          m_projection;
		cartography::Bounds m_bounds;
		cartography::Page   m_page;
	};
}    // namespace coordinates
