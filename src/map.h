// SPDX-License-Identifier: MIT
#pragma once

#include "contours.h"
#include "geography.h"
#include "image.h"
#include "parallel.h"
#include "projection.h"
#include "terrainResult.h"
#include "viewport.h"
#include "worldprojections.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <ranges>
#include <sstream>

inline namespace coordinates
{
	namespace cartography
	{
		template<class T>
		concept Layer = requires(const T& data) {
			{ data.paths() } -> std::same_as<const std::vector<GeographicPath>&>;
		};

		struct Stroke
		{
			Color               color;
			std::vector<Offset> vertices;
		};

		class Drawing
		{
		protected:
			std::optional<Bounds> extent;
			std::vector<Stroke>   strokes;
			const Bounds&         bounds() const
			{
				if (!extent)
					throw std::logic_error("Fit or draw a map first");
				return *extent;
			}
			void setBounds(Bounds b)
			{
				extent = Bounds::fitted(b);
			}
			template<class Consumer>
			void render(Consumer consume) const
			{
				const auto& box = bounds();
				for (const auto& s : strokes)
				{
					const auto& path = s.vertices;
					if (path.size() == 1 && box.contains(path.front()))
						consume(path.front(), path.front(), s.color, true);
					for (std::size_t i = 1; i < path.size(); ++i)
					{
						auto a = path[i - 1], b = path[i];
						if (box.clip(a, b))
							consume(a, b, s.color, false);
					}
				}
			}
			static void save(const std::filesystem::path& file, const std::string& data)
			{
				std::ofstream out(file, std::ios::binary);
				out << data;
				out.close();
				if (!out)
					throw std::runtime_error("Could not write map to " + file.string());
			}
			void svg(const std::filesystem::path& file, Page page, bool physical) const
			{
				std::ostringstream out;
				out.imbue(std::locale::classic());
				out << std::fixed << std::setprecision(4) << "<svg xmlns=\"http://www.w3.org/2000/svg\"";
				if (physical)
					out << " width=\"" << page.width << "pt\" height=\"" << page.height << "pt\"";
				out << " viewBox=\"0 0 " << page.width << " " << page.height
				    << "\">\n"
				       "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n"
				       "<g fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n";
				bool   open = false;
				Offset last{};
				Color  previous{};
				render(
				        [&](Offset a, Offset b, Color c, bool dot)
				        {
					        a = page(a);
					        b = page(b);
					        if (!open || dot || c.r != previous.r || c.g != previous.g || c.b != previous.b || a.east != last.east || a.north != last.north)
					        {
						        if (open)
							        out << "\"/>\n";
						        out << "<path stroke=\"rgb(" << +c.r << "," << +c.g << "," << +c.b << ")\" stroke-width=\"" << (dot ? 3.0 : 1.15) << "\" d=\"M"
						            << a.east << " " << page.height - a.north;
						        open = true;
					        }
					        out << " L" << b.east << " " << page.height - b.north;
					        last     = b;
					        previous = c;
					        if (dot)
					        {
						        out << "\"/>\n";
						        open = false;
					        }
				        });
				if (open)
					out << "\"/>\n";
				out << "</g>\n</svg>\n";
				save(file, out.str());
			}
			void overlay(Image& image, const Page& page) const
			{
				render(
				        [&](Offset a, Offset b, Color c, bool dot)
				        {
					        if (dot)
						        image.disc(page.pixel(a), 2, c);
					        else
						        image.line(page.pixel(a), page.pixel(b), c);
				        });
			}

		public:
			void writeSvg(const std::filesystem::path& path) const
			{
				const auto&  b = bounds();
				const double w = b.right - b.left, h = b.top - b.bottom, s = 1000 / std::max(w, h);
				svg(path, {b, w * s + 24, h * s + 24, 12}, false);
			}
			void writeSvg(const std::filesystem::path& path, units::length::inches<> width, units::length::inches<> height) const
			{
				svg(path, {bounds(), width.value() * 72, height.value() * 72, 24}, true);
			}
			/// Write the same vector strokes to a single physical sheet. PDF uses 72 points per inch.
			void writePdf(const std::filesystem::path& path, units::length::inches<> width, units::length::inches<> height) const
			{
				const Page         page(bounds(), width.value() * 72, height.value() * 72, 24);
				std::ostringstream body, doc;
				body.imbue(std::locale::classic());
				doc.imbue(std::locale::classic());
				body << std::fixed << std::setprecision(5) << "1 J 1 j\n";
				render(
				        [&](Offset a, Offset b, Color c, bool dot)
				        {
					        a = page(a);
					        b = page(b);
					        body << c.r / 255. << " " << c.g / 255. << " " << c.b / 255. << " RG " << (dot ? 3. : 1.15) << " w " << a.east << " " << a.north
					             << " m " << b.east << " " << b.north << " l S\n";
				        });
				doc << std::fixed << std::setprecision(4) << "%PDF-1.4\n";
				std::array<std::streamoff, 4> offsets{};
				const auto                    object = [&](std::size_t id)
				{
					offsets[id - 1] = doc.tellp();
					doc << id << " 0 obj\n";
				};
				object(1);
				doc << "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";
				object(2);
				doc << "<< /Type /Pages /Kids [3 0 R] /Count 1 >>\nendobj\n";
				object(3);
				doc << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " << page.width << " " << page.height << "] /Resources << >> /Contents 4 0 R >>\nendobj\n";
				const auto content = body.str();
				object(4);
				doc << "<< /Length " << content.size() << " >>\nstream\n" << content << "endstream\nendobj\n";
				const auto xref = doc.tellp();
				doc << "xref\n0 5\n0000000000 65535 f \n";
				for (auto offset : offsets)
					doc << std::setfill('0') << std::setw(10) << offset << " 00000 n \n";
				doc << "trailer\n<< /Size 5 /Root 1 0 R >>\nstartxref\n" << xref << "\n%%EOF\n";
				save(path, doc.str());
			}

			[[nodiscard]] Image image(int width, int height) const
			{
				const Page page(bounds(), width, height);
				Image      result(height, width);
				overlay(result, page);
				return result;
			}
		};
	}    // namespace cartography

	/// A fixed geographic view. The first drawing establishes its bounds unless fit() was called.
	/// Paths are stored in projection metres, independent of page units and pixel resolution.
	template<class Projection>
	class Map : public cartography::Drawing
	{
		using Offset = cartography::Offset;
		using Stroke = cartography::Stroke;
		using Bounds = cartography::Bounds;
		using Angle  = units::angle::degrees<>;
		struct Vertex
		{
			double latitude, longitude;
		};
		Projection m_projection;

		template<class Point>
		    requires requires(const Projection& p, const Point& point) { p.project(point); }
		Vertex vertex(const Point& point) const
		{
			const double lat = point.latitude().template to<Angle>().value();
			const double lon = point.longitude().template to<Angle>().value();
			if (!(std::abs(lat) <= 90 && std::isfinite(lon)))
				throw std::invalid_argument("Invalid path coordinate");
			return {lat, std::remainder(lon - m_projection.centralMeridian().value(), 360.)};
		}

		std::optional<Offset> position(Vertex v) const
		{
			const Angle lat(v.latitude), lon(v.longitude + m_projection.centralMeridian().value());
			if (!m_projection.visible(lat, lon))
				return {};
			const auto p = m_projection.project(lat, lon);
			return Offset{p.easting().value(), p.northing().value()};
		}

		// Refine source-coordinate line segments. Each surviving piece is a stroke:
		// clipping must never add an artificial closing edge along a horizon or seam.
		void segment(Vertex a, Vertex b, std::optional<Offset> u, std::optional<Offset> v, std::vector<Stroke>& batch, Color color, int depth = 0) const
		{
			const Vertex mid{(a.latitude + b.latitude) / 2, (a.longitude + b.longitude) / 2};
			const auto   m    = position(mid);
			const double span = std::max(std::abs(a.latitude - b.latitude), std::abs(a.longitude - b.longitude));
			if (!u && !v && !m && span <= 1.)
				return;
			if (u && v && m && span <= 5.)
			{
				const double dx = v->east - u->east, dy = v->north - u->north;
				const double length = std::hypot(dx, dy);
				const double error  = length == 0 ? std::hypot(m->east - u->east, m->north - u->north) :
				                                    std::abs(dx * (m->north - u->north) - dy * (m->east - u->east)) / length;
				if (error <= std::max(0.1, 0.0005 * length))
				{
					if (batch.empty() || batch.back().vertices.size() < 2 || batch.back().vertices.back().east != u->east ||
					    batch.back().vertices.back().north != u->north)
						batch.push_back({color, {*u}});
					batch.back().vertices.push_back(*v);
					return;
				}
			}
			if (depth >= 25)
			{
				if (u && v && m)
					throw std::domain_error("Map edge too close to a projection singularity");
				return;
			}
			segment(a, mid, u, m, batch, color, depth + 1);
			segment(mid, b, m, v, batch, color, depth + 1);
		}

		void edge(Vertex a, Vertex b, std::vector<Stroke>& batch, Color color) const
		{
			double delta = b.longitude - a.longitude;
			if (std::abs(delta) > 180)
			{
				const double side = delta > 0 ? -180. : 180.;
				b.longitude += 2 * side;
				if constexpr (Projection::wraps)
				{
					if (b.longitude == a.longitude)
					{
						segment(a, b, position(a), position(b), batch, color);
						return;
					}
					double           lat   = std::lerp(a.latitude, b.latitude, (side - a.longitude) / (b.longitude - a.longitude));
					constexpr double eps   = 1e-9;
					double           limit = std::copysign(180. - eps, side);
					Vertex           end{lat, limit}, start{lat, -limit};
					b.longitude -= 2 * side;
					if (a.longitude != side)
						segment(a, end, position(a), position(end), batch, color);
					if (b.longitude != -side)
						segment(start, b, position(start), position(b), batch, color);
					return;
				}
			}
			segment(a, b, position(a), position(b), batch, color);
		}

		template<std::ranges::input_range Range>
		void path(const Range& points, bool close, std::vector<Stroke>& batch, Color color) const
		{
			auto       it  = std::ranges::begin(points);
			const auto end = std::ranges::end(points);
			if (it == end)
				return;
			const Vertex first = vertex(*it);
			Vertex       last  = first;
			if (++it == end)
			{
				if (auto p = position(first))
					batch.push_back({color, {*p}});
				return;
			}
			for (; it != end; ++it)
			{
				const Vertex next = vertex(*it);
				edge(last, next, batch, color);
				last = next;
			}
			if (close && (first.latitude != last.latitude || first.longitude != last.longitude))
				edge(last, first, batch, color);
		}
		static Bounds measure(const std::vector<Stroke>& batch)
		{
			if (batch.empty())
				throw std::domain_error("No visible geometry to fit");
			auto   p = batch.front().vertices.front();
			Bounds b{p.east, p.north, p.east, p.north};
			for (const auto& s : batch)
				for (auto v : s.vertices)
					b.include(v);
			return b;
		}
		void append(std::vector<Stroke> batch)
		{
			if (!extent)
				setBounds(measure(batch));
			strokes.insert(strokes.end(), std::make_move_iterator(batch.begin()), std::make_move_iterator(batch.end()));
		}
		void features(const cartography::Layer auto& source, Color color, bool polygonsOnly)
		{
			std::vector<Stroke> batch;
			for (const auto& item : source.paths())
				if (!polygonsOnly || item.closed)
					path(item.points, item.closed, batch, color);
			append(std::move(batch));
		}

	public:
		explicit Map(const Projection& projection)
		    : m_projection(projection)
		{
		}
		[[nodiscard]] const Projection& projection() const
		{
			return m_projection;
		}

		/// Use the same fitted extent, scale and pixel centres as image().
		[[nodiscard]] Viewport<Projection> viewport(int width, int height) const
		{
			return Viewport<Projection>(m_projection, bounds(), width, height);
		}

		/// Fix the view from two opposite corners in the projected plane.
		void fit(const typename Projection::Point& a, const typename Projection::Point& b)
		{
			setBounds(Bounds::through(m_projection, a, b));
		}
		void fit(const cartography::Layer auto& area)
		{
			std::vector<Stroke> batch;
			for (const auto& item : area.paths())
				path(item.points, item.closed, batch, {});
			setBounds(measure(batch));
		}
		void outline(const cartography::Layer auto& land, Color color = {})
		{
			features(land, color, true);
		}
		void draw(const cartography::Layer auto& featuresToDraw, Color color = {})
		{
			features(featuresToDraw, color, false);
		}

		/// Draw elevation lines with the same projection and clipping as other layers.
		/// locate(column, row) maps fractional sample indices to a geographic location.
		template<class Sample>
		void contours(const ElevationGrid<Sample>& grid, units::meters<> interval, const auto& locate, Color color = {})
		{
			std::vector<Stroke> batch;
			grid.contours(interval, [&](const ContourSegment& s)
			{
				edge(vertex(locate(s.a.x, s.a.y)), vertex(locate(s.b.x, s.b.y)), batch, color);
			});
			if (!extent)
			{
				// Follow the border posts even on flat terrain. Joining just the corners
				// can cut across the date line or miss a curved grid's widest point.
				const double right = grid.width() - 1, bottom = grid.height() - 1;
				std::vector<Stroke> border;
				for (double y : {0., bottom})
					path(std::views::iota(0, grid.width()) | std::views::transform([&](double x) { return locate(x, y); }), false, border, {});
				for (double x : {0., right})
					path(std::views::iota(0, grid.height()) | std::views::transform([&](double y) { return locate(x, y); }), false, border, {});
				setBounds(measure(border));
			}
			append(std::move(batch));
		}

		/// Use the tile's native spacing and height reference. Leave voids open.
		void contours(const AbstractTile& tile, units::meters<> interval, Color color = {})
		{
			const algorithmDetail::TerrainGrid posts(tile.metadata(), Angle(0));
			const auto sample = [&](int x, int y)
			{
				try
				{
					return tile.elevation(posts.latitude(y), posts.longitude(x));
				}
				catch (const TerrainException& e)
				{
					if (e.error() != TerrainError::NoData)
						throw;
					return units::meters<>(std::numeric_limits<double>::quiet_NaN());
				}
			};
			const auto locate = [&](double x, double y)
			{
				return GeographicLocation<WGS84_G1674>(posts.latitude(y), posts.longitude(x));
			};
			contours(ElevationGrid(posts.width, posts.height, sample), interval, locate, color);
		}
		template<std::ranges::input_range Track>
		    requires requires(const Projection& p, std::ranges::range_reference_t<const Track> point) { p.project(point); }
		void draw(const Track& track, Color color = {})
		{
			std::vector<Stroke> batch;
			path(track, false, batch, color);
			append(std::move(batch));
		}
		using Drawing::image;
		/// Inverse sample the terrain raster before applying the vector strokes.
		[[nodiscard]] Image image(int width, int height, const HillshadeCanvas& terrain) const
		{
			const cartography::Page page(bounds(), width, height);
			Image                   result(height, width);
			const auto&             rgb = terrain.base().rgb();
			const auto&             box = bounds();
			using Length                = units::length::meters<>;
			const auto sample           = [&](double east, double north)
			{
				try
				{
					return terrain.project(m_projection.unproject(Length(east), Length(north)));
				}
				catch (const std::domain_error&)
				{
					return Pixel{-1, -1};
				}
			};
			const auto paint = [&](int row, int col, int sourceRow, int sourceCol)
			{
				const auto i = 3 * (static_cast<std::size_t>(sourceRow) * terrain.columns() + sourceCol);
				result.plot({row, col}, {rgb[i], rgb[i + 1], rgb[i + 2]});
			};

			// On a rectangular cylindrical grid, longitude depends only on the column
			// and latitude only on the row. Reuse the same inverse and rounding rules.
			if constexpr (std::same_as<Projection, Mercator> || std::same_as<Projection, WebMercator> || std::same_as<Projection, Equirectangular>)
			{
				std::vector<int> columns(width, -1);
				for (int col = 0; col < width; ++col)
				{
					const auto x = page.easting(col);
					if (x >= box.left && x <= box.right)
						columns[col] = sample(x, 0).column;
				}
				algorithmDetail::parallelRows(
				        height,
				        [&](std::size_t index)
				        {
					        const auto row = static_cast<int>(index);
					        const auto y   = page.northing(row);
					        if (y < box.bottom || y > box.top)
						        return;
					        const int sourceRow = sample(0, y).row;
					        if (sourceRow < 0 || sourceRow >= terrain.rows())
						        return;
					        for (int col = 0; col < width; ++col)
					        {
						        const int sourceCol = columns[col];
						        if (sourceCol >= 0 && sourceCol < terrain.columns())
							        paint(row, col, sourceRow, sourceCol);
					        }
				        },
				        1 + 32767 / width);
			}
			else
			{
				algorithmDetail::parallelRows(
				        height,
				        [&](std::size_t index)
				        {
					        const int  row = static_cast<int>(index);
					        const auto y   = page.northing(row);
					        if (y < box.bottom || y > box.top)
						        return;
					        for (int col = 0; col < width; ++col)
					        {
						        const auto x = page.easting(col);
						        if (x < box.left || x > box.right)
							        continue;
						        const auto pixel = sample(x, y);
						        if (pixel.row >= 0 && pixel.row < terrain.rows() && pixel.column >= 0 && pixel.column < terrain.columns())
							        paint(row, col, pixel.row, pixel.column);
					        }
				        },
				        1 + 2047 / width);
			}
			overlay(result, page);
			return result;
		}
	};
}    // namespace coordinates
