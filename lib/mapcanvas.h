// SPDX-License-Identifier: MIT
#pragma once

#include "image.h"
#include "viewport.h"
#include <optional>
#include <ranges>
#include <string>

inline namespace coordinates
{
	namespace cartography
	{
		template<class T>
		concept Location = requires(const T& p) {
			p.latitude().template to<degrees<>>();
			p.longitude().template to<degrees<>>();
		};
	}    // namespace cartography

	/// A drawable frame on a north-up geographic tile. The frame owns its RGB pixels
	/// and borrows its background's geodetic projection, so keep the tile canvas alive.
	template<class Background>
	    requires requires(const Background& source, degrees<> latitude, degrees<> longitude) {
		    { source.blank() } -> std::same_as<Image>;
		    { source.project(latitude, longitude) } -> std::same_as<Pixel>;
	    }
	class MapCanvas
	{
	public:
		explicit MapCanvas(const Background& background)
		    : m_background(background)
		    , m_image(background.blank())
		{
		}
		MapCanvas(const Background&&) = delete;

		[[nodiscard]] const Image& image() const
		{
			return m_image;
		}

		void writePpm(const std::string& path) const
		{
			m_background.writePpm(m_image, path);
		}

		void plot(const cartography::Location auto& point, Color color)
		{
			m_image.plot(project(point), color);
		}
		void marker(const cartography::Location auto& point, int radius, Color color)
		{
			// Image::disc uses signed integer squared pixel distances.
			if (radius < 0 || radius > 32767)
				throw std::invalid_argument("Marker radius outside pixel range");
			const Pixel p = project(point);
			if (p.row >= -radius && p.column >= -radius && p.row - radius < m_image.rows() && p.column - radius < m_image.columns())
				m_image.disc(p, radius, color);
		}

		/// Join endpoints on the tile. This is a graphic, without a visibility or range test.
		void drawRay(const cartography::Location auto& from, const cartography::Location auto& to, Color color)
		{
			const auto a = location(from), b = location(to);
			connect(a, b, color);
		}
		template<std::ranges::input_range Track>
		    requires cartography::Location<std::ranges::range_value_t<Track>>
		void drawTrack(Track&& track, Color color)
		{
			std::optional<Site> previous;
			for (const auto& point : track)
			{
				const auto current = location(point);
				if (previous)
					connect(*previous, current, color);
				previous = current;
			}
		}

		/// A course symbol with a marked nose. Its wing indicates signed bank,
		/// rotated clockwise from level for positive bank. All lengths here are pixels.
		void drawAircraft(const cartography::Location auto& point, angles::Azimuth heading, degrees<> bank, Color color)
		{
			const auto centre = project(point);
			const auto yaw    = heading.to<units::angle::radians<>>().value();
			const auto tilt   = yaw + units::angle::radians<>(bank).value();
			if (!std::isfinite(yaw) || !std::isfinite(tilt))
				throw std::invalid_argument("Nonfinite aircraft angle");
			if (centre.row < -18 || centre.column < -18 || centre.row - 18 >= m_image.rows() || centre.column - 18 >= m_image.columns())
				return;
			auto tip = [&](double row, double col)
			{
				return Pixel{centre.row + static_cast<int>(std::lround(row)), centre.column + static_cast<int>(std::lround(col))};
			};
			const auto nose = tip(-16 * std::cos(yaw), 16 * std::sin(yaw));
			m_image.line(nose, tip(12 * std::cos(yaw), -12 * std::sin(yaw)), color);
			m_image.disc(nose, 2, color);
			const auto row = 14 * std::sin(tilt), col = 14 * std::cos(tilt);
			m_image.line(tip(-row, -col), tip(row, col), color);
		}

	private:
		struct Site
		{
			degrees<> latitude, longitude;
		};
		static Site location(const cartography::Location auto& point)
		{
			const Site site{point.latitude().template to<degrees<>>(), point.longitude().template to<degrees<>>()};
			if (!cartography::within(site.latitude.value(), 90) || !cartography::within(site.longitude.value(), 180))
				throw std::invalid_argument("Outside geographic tile coordinates");
			return site;
		}
		Pixel project(const cartography::Location auto& point) const
		{
			const auto p = location(point);
			return m_background.project(p.latitude, p.longitude);
		}
		void connect(Site a, Site b, Color color)
		{
			// Use the short longitude span. A track crossing 180 degrees must
			// appear at the two edges rather than across the middle of a world tile.
			const double delta = (b.longitude - a.longitude).value();
			if (std::abs(delta) <= 180)
				stroke(a, b, color);
			else
			{
				const auto turn = degrees<>(std::copysign(360., delta));
				stroke(a, {b.latitude, b.longitude - turn}, color);
				stroke({a.latitude, a.longitude + turn}, b, color);
			}
		}
		void stroke(Site from, Site to, Color color)
		{
			const auto pixel = [&](Site point)
			{
				const auto p = m_background.project(point.latitude, point.longitude);
				return cartography::Offset{static_cast<double>(p.column), -static_cast<double>(p.row)};
			};
			auto                      a = pixel(from), b = pixel(to);
			const cartography::Bounds bounds{0, 1.0 - m_image.rows(), m_image.columns() - 1.0, 0};
			const auto                address = [](cartography::Offset p)
			{
				return Pixel{static_cast<int>(std::lround(-p.north)), static_cast<int>(std::lround(p.east))};
			};
			if (bounds.clip(a, b))
				m_image.line(address(a), address(b), color);
		}
		const Background& m_background;
		Image             m_image;
	};
}    // namespace coordinates
