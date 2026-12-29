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
/// @file terrain.h
/// @brief Referenced elevation queries for terrain sources.

#pragma once

#include "angles.h"
#include "frameOfReference.h"
#include "heightKinds.h"
#include "terrainResult.h"

#include <concepts>
#include <limits>
#include <type_traits>
#include <utility>

inline namespace coordinates
{
	enum class TerrainSurface { Ground, TopSurface, Unspecified };

	/// One referenced elevation. A geoid can be named even when its correction table is unavailable.
	template<class Horizontal, class Vertical, TerrainSurface Surface>
	    requires is_horizontal_datum<Horizontal> && (!is_datum<Horizontal>) &&
	             (std::same_as<Vertical, typename Horizontal::reference_ellipsoid> ||
	              (std::same_as<geoid_reference_ellipsoid_t<Vertical>, typename Horizontal::reference_ellipsoid> &&
	               (is_geoid<Vertical> || std::same_as<typename Vertical::height_type, heights::Orthometric>)))
	struct Elevation
	{
		using horizontal_datum   = Horizontal;
		using vertical_reference = Vertical;
		using height_type        = std::conditional_t<is_ellipsoid<Vertical>, heights::Ellipsoidal, heights::Orthometric>;

		static constexpr TerrainSurface surface = Surface;
		explicit constexpr Elevation(height_type value) : height(value) {}
		height_type height;
	};

	inline namespace traits
	{
		template<class T>
		inline constexpr bool is_terrain_sample = false;

		template<class H, class V, TerrainSurface S>
		inline constexpr bool is_terrain_sample<TerrainResult<Elevation<H, V, S>>> = true;

		/// Readers only implement this one operation. All coordinates arrive in the source's horizontal frame.
		template<class T>
		concept is_terrain_source = requires(const T& source, const angles::Latitude& lat, const angles::Longitude& lon)
		{
			requires is_terrain_sample<decltype(source.sample(lat, lon))>;
		};
	}

	/// One selected dataset. Keep file handles, grid layout and cache policy inside its source.
	template<is_terrain_source Source>
	class Terrain
	{
	public:
		using result_type = decltype(std::declval<const Source&>().sample(std::declval<const angles::Latitude&>(),
		                                                                  std::declval<const angles::Longitude&>()));
		using elevation_type = typename result_type::value_type;

		explicit constexpr Terrain(Source source)
		    : m_source(std::move(source))
		{
		}

		/// Coordinates are in this dataset's horizontal frame. Normalize +180 to -180 before lookup.
		[[nodiscard]] constexpr result_type elevation(angles::Latitude lat, angles::Longitude lon) const
		{
			if (!(lat.raw() >= -90 && lat.raw() <= 90 && lon.raw() >= -180 && lon.raw() <= 180))
				return std::unexpected(TerrainError::InvalidLocation);

			if (lon.raw() == 180)
				lon = angles::Longitude(-180_deg);
			auto result = m_source.sample(std::as_const(lat), std::as_const(lon));
			constexpr auto maxHeight = std::numeric_limits<double>::max();
			if (result && !(result->height.raw() >= -maxHeight && result->height.raw() <= maxHeight))
				return std::unexpected(TerrainError::ReadFailure);
			return result;
		}

		/// Accept a geodetic point or an inverse projection in the same horizontal frame. Ignore altitude.
		template<class Location>
		    requires std::same_as<ecef_horizontal_datum_t<typename Location::datum_type>, typename elevation_type::horizontal_datum> &&
		             requires(const Location& p) {
			             { p.latitude() } -> std::same_as<angles::Latitude>;
			             { p.longitude() } -> std::same_as<angles::Longitude>;
		             }
		[[nodiscard]] constexpr result_type elevation(const Location& p) const
		{
			return elevation(p.latitude(), p.longitude());
		}

	private:
		Source m_source;
	};
}    // namespace coordinates
