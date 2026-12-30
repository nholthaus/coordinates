// SPDX-License-Identifier: MIT
#pragma once

#include "globeview.h"
#include "map.h"
#include <functional>

inline namespace coordinates
{
	namespace bodies
	{
		/// A body-fixed reference surface. The tag deliberately supplies no terrestrial frame transform.
		template<meters<> Equatorial, meters<> Polar>
		struct Spheroid
		{
			static_assert(Equatorial >= Polar && Polar > 0_m);
			using reference_ellipsoid = Spheroid;
			static constexpr auto a()
			{
				return Equatorial;
			}
			static constexpr auto b()
			{
				return Polar;
			}
		};
		using Moon = Spheroid<1737400_m, 1737400_m>;
		using Mars = Spheroid<3396190_m, 3376200_m>;
	}    // namespace bodies

	/// North-up view direction and output raster. At zoom 1 the diameter fits the shorter side.
	struct GlobeCamera
	{
		angles::Latitude  latitude;
		angles::Longitude longitude;
		int               width = 800, height = 800;
		double            zoom = 1;
	};

	/// A half-open visibility interval. Two successive boundary sets can change
	/// over at the same time without ever drawing both in one frame.
	class GlobeInterval
	{
		using Time = units::time::seconds<>;
		Time m_start, m_stop;

	public:
		GlobeInterval()
		    : m_start(-std::numeric_limits<double>::infinity())
		    , m_stop(std::numeric_limits<double>::infinity())
		{
		}
		GlobeInterval(Time start, Time stop)
		    : m_start(start)
		    , m_stop(stop)
		{
			if (!(start < stop))
				throw std::invalid_argument("Invalid globe interval");
		}

		[[nodiscard]] bool contains(Time time) const
		{
			return time >= m_start && time < m_stop;
		}
	};

	/// Elapsed time and position on a moving layer, relative to the caller's clock origin.
	template<class Point>
	struct GlobeSample
	{
		units::time::seconds<> time;
		Point                  position;
	};

	namespace globeDetail
	{
		template<class P, class Datum>
		concept Position = std::same_as<std::remove_cvref_t<P>, GeographicLocation<Datum>> || requires(const P& p) {
			requires std::same_as<typename std::remove_cvref_t<P>::datum_type, Datum>;
			{ p.latitude() } -> std::same_as<angles::Latitude>;
			{ p.longitude() } -> std::same_as<angles::Longitude>;
			{ p.altitude() } -> std::same_as<heights::Ellipsoidal>;
		};

		template<class P, class Datum>
		concept Sample = requires(const P& p) {
			requires Position<decltype(p.position), Datum>;
			{ p.time } -> std::convertible_to<units::time::seconds<>>;
		};
	}    // namespace globeDetail

	/// @brief A reusable, headless scene. Camera changes reuse the original geographic paths.
	/// @tparam Datum An ellipsoidal datum or a reference body such as bodies::Moon.
	/// @details The renderer samples surface colour, illuminates it and strokes visible
	///          features in drawing order. Each frame owns its pixels.
	template<class Datum = WGS84_G1674>
	class Globe
	{
		using Axes       = typename Datum::reference_ellipsoid;
		using Location   = GeographicLocation<Datum>;
		using Time       = units::time::seconds<>;
		using Projection = GlobeView::Projection;
		using Offset     = cartography::Offset;
		using Bounds     = cartography::Bounds;
		using Page       = cartography::Page;

		struct Vertex
		{
			double latitude, longitude, height, time;
		};
		struct Path
		{
			Color               color;
			bool                timed;
			std::vector<Vertex> points;
			GlobeInterval       interval;
		};

		std::vector<Path>              m_paths;
		std::function<Color(Location)> m_surface;
		std::optional<Location>        m_sun;

		static Vertex vertex(const globeDetail::Position<Datum> auto& p, double time = 0)
		{
			double height = 0;
			if constexpr (requires { p.altitude(); })
				height = p.altitude().raw();
			const double lat = p.latitude().raw(), lon = p.longitude().raw();
			if (!(std::abs(lat) <= 90 && std::isfinite(lon) && std::isfinite(height) && std::isfinite(time)))
				throw std::invalid_argument("Invalid globe position or time");
			return {lat, std::remainder(lon, 360.), height, time};
		}

		// Interpolate within a source segment, taking the short longitude interval.
		static Vertex between(Vertex a, Vertex b, double f)
		{
			return {std::lerp(a.latitude, b.latitude, f),
			        a.longitude + std::remainder(b.longitude - a.longitude, 360.) * f,
			        std::lerp(a.height, b.height, f),
			        std::lerp(a.time, b.time, f)};
		}

		struct Frame
		{
			GlobeView view;
			Bounds    bounds;
			Page      page;

			static Bounds window(const GlobeCamera& camera)
			{
				const auto [latitude, longitude, width, height, zoom] = camera;
				if (!(width >= 2 && height >= 2 && static_cast<std::size_t>(width) <= std::numeric_limits<std::size_t>::max() / 3 / height &&
				      width <= std::numeric_limits<int>::max() / 4 && height <= std::numeric_limits<int>::max() / 4 && std::abs(latitude.raw()) <= 90 &&
				      std::isfinite(longitude.raw()) && std::isfinite(zoom) && zoom > 0))
					throw std::invalid_argument("Invalid globe camera");
				const double diameter = (std::min(width, height) - 1) * zoom;
				const double x = (width - 1) / diameter, y = (height - 1) / diameter;
				if (!(x > 0 && y > 0 && std::isfinite(x + x) && std::isfinite(y + y)))
					throw std::invalid_argument("Invalid globe zoom");
				return {-x, -y, x, y};
			}

			explicit Frame(const GlobeCamera& camera)
			    : view(camera.latitude.raw(), camera.longitude.raw(), Axes::a().value(), Axes::b().value())
			    , bounds(window(camera))
			    , page(bounds, camera.width, camera.height)
			{
			}

			Projection project(Vertex p) const
			{
				return view.project(p.latitude, p.longitude, p.height);
			}

			void marker(Image& image, Projection p, Color color) const
			{
				const Offset point{p.east, p.north};
				if (p.visible && bounds.contains(point))
					image.disc(page.pixel(point), 2, color);
			}

			// Adapt to pixel error and split horizon crossings before projecting a
			// chord. Never join separated visible runs through the back of the globe.
			void segment(Image& image, Color color, Vertex a, Vertex b, Projection u, Projection v, unsigned depth = 0) const
			{
				const Vertex middle = between(a, b, .5);
				const auto   m      = project(middle);
				const double span   = std::max(std::abs(a.latitude - b.latitude), std::abs(std::remainder(a.longitude - b.longitude, 360.)));
				if (!m.visible && !u.visible && !v.visible && span <= 1)
					return;
				const double error = std::max(std::abs(m.east - (u.east + v.east) * .5), std::abs(m.north - (u.north + v.north) * .5)) * page.scale;
				if (u.visible && m.visible && v.visible && (depth >= 18 || (span <= 5 && error < .25)))
				{
					Offset first{u.east, u.north}, last{v.east, v.north};
					if (bounds.clip(first, last))
						image.line(page.pixel(first), page.pixel(last), color);
				}
				else if (depth < 18)
				{
					segment(image, color, a, middle, u, m, depth + 1);
					segment(image, color, middle, b, m, v, depth + 1);
				}
			}

			void draw(Image& image, const Path& path, double time) const
			{
				const auto& points = path.points;
				if (path.timed && (time < points.front().time || time > points.back().time))
					return;
				auto a = points.front();
				auto u = project(a);
				for (std::size_t i = 1; i < points.size(); ++i)
				{
					auto b = points[i];
					if (path.timed && b.time > time)
						b = between(a, b, (time - a.time) / (b.time - a.time));
					const auto v = project(b);
					segment(image, path.color, a, b, u, v);
					u = v;
					a = b;
					if (path.timed && points[i].time >= time)
						break;
				}
				if (points.size() == 1 || path.timed)
					marker(image, u, path.color);
			}
		};

	public:
		/// Supply the surface colour at a location. The callback is copied and
		/// may be called concurrently when multiple rendering threads are requested.
		void terrain(std::function<Color(Location)> surface)
		{
			m_surface = std::move(surface);
		}

		/// Colour a compatible Terrain by its native elevation, without changing
		/// the reference surface. Missing terrain keeps the globe's base colour.
		template<class Source>
		    requires requires(const Terrain<Source>& field, const Location& p) { field.elevation(p); }
		void terrain(Terrain<Source> field)
		{
			m_surface = [field = std::move(field)](const Location& p)
			{
				const auto sample = field.elevation(p);
				if (!sample)
					return base;
				const double t = std::clamp(sample->height.raw() / 4000., 0., 1.);
				return Color{channel(.24 + .67 * t), channel(.42 + .47 * t), channel(.33 + .49 * t)};
			};
		}

		/// Set the body-fixed direction of the Sun by the coordinates beneath it.
		void illuminate(const globeDetail::Position<Datum> auto& sun)
		{
			const auto point = vertex(sun);
			m_sun.emplace(degrees<>(point.latitude), degrees<>(point.longitude));
		}

		/// Draw a marker at a typed position in this body's frame.
		void draw(const globeDetail::Position<Datum> auto& point, Color color = {255, 194, 90}, GlobeInterval interval = {})
		{
			m_paths.push_back({color, false, {vertex(point)}, interval});
		}

		/// Copy a geographic track, or a strictly increasing range of GlobeSample values.
		template<std::ranges::input_range Track>
		    requires(globeDetail::Position<std::ranges::range_reference_t<const Track>, Datum> ||
		             globeDetail::Sample<std::ranges::range_reference_t<const Track>, Datum>)
		void draw(const Track& track, Color color = {255, 194, 90}, GlobeInterval interval = {})
		{
			constexpr bool timed = globeDetail::Sample<std::ranges::range_reference_t<const Track>, Datum>;
			Path           path{color, timed, {}, interval};
			for (const auto& p : track)
			{
				if constexpr (timed)
				{
					const Time time = p.time;
					if (!path.points.empty() && !(time.value() > path.points.back().time))
						throw std::invalid_argument("Globe samples must increase in time");
					path.points.push_back(vertex(p.position, time.value()));
				}
				else
					path.points.push_back(vertex(p));
			}
			if (!path.points.empty())
				m_paths.push_back(std::move(path));
		}

		/// Draw each path separately, including islands, inner boundaries and point placemarks.
		void draw(const cartography::Layer auto& features, Color color = {187, 218, 233}, GlobeInterval interval = {})
		    requires std::same_as<Datum, WGS84_G1674>
		{
			for (const auto& path : features.paths())
				draw(path.points, color, interval);
		}

		/// Recover a geographic location from a raster pixel. Empty in space or off the page.
		[[nodiscard]] static std::optional<Location> pick(const GlobeCamera& camera, Pixel pixel)
		{
			const Frame frame(camera);
			if (pixel.row < 0 || pixel.column < 0 || pixel.row >= camera.height || pixel.column >= camera.width)
				return {};
			const auto p = frame.view.pick(frame.page.easting(pixel.column), frame.page.northing(pixel.row));
			if (!p.valid)
				return {};
			return Location(degrees<>(p.latitude), degrees<>(p.longitude));
		}

		/// Render one RGB frame. Timed tracks show the trail and interpolated
		/// marker only during the closed interval covered by their samples.
		[[nodiscard]] Image render(const GlobeCamera& camera, Time time = 0_s, std::size_t threads = 1) const
		{
			const Frame frame(camera);
			if (!std::isfinite(time.value()))
				throw std::invalid_argument("Invalid globe time");
			Image        image(camera.height, camera.width, {2, 7, 16});
			const double sunLatitude  = m_sun ? m_sun->latitude().raw() * cartography::rad : 0;
			const double sunLongitude = m_sun ? m_sun->longitude().raw() : 0;
			const double z = std::sin(sunLatitude), r = std::cos(sunLatitude);
			algorithmDetail::parallelRows(
			        camera.height,
			        [&](std::size_t index)
			        {
				        const int    row   = static_cast<int>(index);
				        const double north = frame.page.northing(row);
				        for (int column = 0; column < camera.width; ++column)
				        {
					        const auto p = frame.view.pick(frame.page.easting(column), north);
					        if (!p.valid)
						        continue;
					        Color color = m_surface ? m_surface(Location(degrees<>(p.latitude), degrees<>(p.longitude))) : base;
					        if (m_sun)
					        {
						        const double phi    = p.latitude * cartography::rad;
						        const double cosine = z * std::sin(phi) + r * std::cos(phi) * std::cos((p.longitude - sunLongitude) * cartography::rad);
						        const double light  = (.08 + .92 * std::max(0., cosine)) / 255;
						        color               = {channel(light * color.r), channel(light * color.g), channel(light * color.b)};
					        }
					        image.plot({row, column}, color);
				        }
			        },
			        8,
			        threads);
			for (const auto& path : m_paths)
				if (path.interval.contains(time))
					frame.draw(image, path, time.value());
			return image;
		}

	private:
		static constexpr Color base{31, 76, 109};
	};
}    // namespace coordinates
