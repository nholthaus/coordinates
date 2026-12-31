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

#include <cmath>
#include <concepts>
#include <limits>
#include <type_traits>
#include <utility>

inline namespace coordinates
{
	enum class TerrainSurface { Ground, TopSurface, Unspecified };

	// Native grid coordinates carry no realization or transformation to another frame.
	namespace terrainReferences
	{
		struct NAD83 {};
		struct NAVD88 {};
	}

	namespace terrainDetail
	{
		template<class Horizontal, class Vertical>
		concept nativeNAD83 = std::same_as<Horizontal, terrainReferences::NAD83> &&
		                      std::same_as<Vertical, terrainReferences::NAVD88>;

		// A dataset can name a vertical reference even in builds that omit its correction table.
		template<class Vertical>
		inline constexpr bool hasCorrection = is_vertical_datum<Vertical>
#if !defined(COORDINATES_ENABLE_EGM96) || !COORDINATES_ENABLE_EGM96
		                                      && !std::same_as<Vertical, geoids::EGM96>
#endif
#if !defined(COORDINATES_ENABLE_GEOID12A) || !COORDINATES_ENABLE_GEOID12A
		                                      && !std::same_as<Vertical, geoids::GEOID12A>
#endif
#if !defined(COORDINATES_ENABLE_USGG2012) || !COORDINATES_ENABLE_USGG2012
		                                      && !std::same_as<Vertical, geoids::USGG2012>
#endif
		        ;

		/// Keep matching references exact, even when no model is linked. Only the height changes.
		template<class From, class To>
		[[nodiscard]] TerrainResult<meters<>> convertHeight(degrees<> lat, degrees<> lon, meters<> height)
		{
			if constexpr (std::same_as<From, To>)
				return height;
			else if constexpr (!hasCorrection<From> || !hasCorrection<To>)
				return std::unexpected(TerrainError::ConversionUnavailable);
			else
			{
				if (!(lat >= -90_deg && lat <= 90_deg && lon >= -180_deg && lon <= 180_deg))
					return std::unexpected(TerrainError::InvalidLocation);
				try
				{
					const auto h = traits::detail::convertToEllipsoidHeight<From>(lat, lon, height);
					const auto converted = traits::detail::convertFromEllipsoidHeight<To>(lat, lon, h);
					if (!std::isfinite(converted.value()))
						return std::unexpected(TerrainError::ConversionUnavailable);
					return converted;
				}
				catch (const TerrainException& error)
				{
					return std::unexpected(error.error());
				}
				catch (const std::runtime_error&)
				{
					// Regional geoid tables reject a point outside their bounds.
					return std::unexpected(TerrainError::ConversionUnavailable);
				}
			}
		}
	}

	/// One referenced elevation. A geoid can be named even when its correction table is unavailable.
	template<class Horizontal, class Vertical, TerrainSurface Surface>
	    requires terrainDetail::nativeNAD83<Horizontal, Vertical> ||
	             (is_horizontal_datum<Horizontal> && (!is_datum<Horizontal>) &&
	              (std::same_as<Vertical, typename Horizontal::reference_ellipsoid> ||
	               (std::same_as<geoid_reference_ellipsoid_t<Vertical>, typename Horizontal::reference_ellipsoid> &&
	                (is_geoid<Vertical> || std::same_as<typename Vertical::height_type, heights::Orthometric>))))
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

		/// A supplied undulation grid must match this source's vertical reference.
		/// Changing height reference preserves both the horizontal frame and the surface.
		template<class Model>
		    requires std::same_as<Model, typename elevation_type::vertical_reference> &&
		             requires(const Model& model, angles::Latitude lat, angles::Longitude lon, heights::Orthometric h) {
			             { model.ellipsoidal(lat, lon, h) } -> std::same_as<TerrainResult<heights::Ellipsoidal>>;
		             }
		[[nodiscard]] auto elevation(angles::Latitude lat, angles::Longitude lon, const Model& model) const
		{
			using Reading = Elevation<typename elevation_type::horizontal_datum, typename Model::reference_ellipsoid,
			                          elevation_type::surface>;
			return elevation(lat, lon).and_then([&](const auto& point) {
				return model.ellipsoidal(lat, lon, point.height).transform([](auto h) { return Reading{h}; });
			});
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

		template<class Location, class Model>
		    requires requires(const Terrain& terrain, const Location& p, const Model& model) {
			    terrain.elevation(p);
			    terrain.elevation(p.latitude(), p.longitude(), model);
		    }
		[[nodiscard]] auto elevation(const Location& p, const Model& model) const
		{
			return elevation(p.latitude(), p.longitude(), model);
		}

		/// Measure clearance in the source reference. A top-surface model cannot identify bare ground.
		template<class Position>
		    requires (elevation_type::surface != TerrainSurface::TopSurface) &&
		             requires(const Terrain& field, const Position& p) {
			             field.elevation(p);
			             typename Position::datum_type::vertical_datum;
			             p.altitude();
		             }
		[[nodiscard]] TerrainResult<heights::Clearance> heightAboveGround(const Position& p) const
		{
			const auto ground = elevation(p);
			if (!ground)
				return std::unexpected(ground.error());
			const auto height = terrainDetail::convertHeight<typename Position::datum_type::vertical_datum,
			                                                typename elevation_type::vertical_reference>(
			    p.latitude().template to<degrees<>>(), p.longitude().template to<degrees<>>(),
			    p.altitude().template to<meters<>>());
			if (!height)
				return std::unexpected(height.error());
			return heights::Clearance(*height - ground->height.template to<meters<>>());
		}

	private:
		Source m_source;
	};

	namespace terrainDetail
	{
		// A reader may supply a default source for its horizontal reference.
		template<class Horizontal>
		struct DefaultSource {};

		template<class Datum, class Source>
		    requires std::same_as<typename Datum::horizontal_datum, typename Terrain<Source>::elevation_type::horizontal_datum> &&
		             (Terrain<Source>::elevation_type::surface != TerrainSurface::TopSurface) &&
		             (!is_topography<typename Datum::vertical_datum>)
		[[nodiscard]] const Terrain<Source>& groundFor(const Terrain<Source>& terrain) { return terrain; }

		template<class Datum>
		    requires is_terrain_source<DefaultSource<typename Datum::horizontal_datum>> &&
		             (!is_topography<typename Datum::vertical_datum>)
		[[nodiscard]] auto groundFor(const heights::DefaultTerrain&)
		{
			return Terrain{DefaultSource<typename Datum::horizontal_datum>{}};
		}

		template<class Datum, class Dataset>
		[[nodiscard]] meters<> resolveHeight(degrees<> lat, degrees<> lon, const heights::AboveGroundLevel<Dataset>& agl)
		{
			const auto ground = valueOrThrow(groundFor<Datum>(agl.terrain).elevation(lat, lon));
			const auto height = ground.height.template to<meters<>>() + agl.height.template to<meters<>>();
			return valueOrThrow(convertHeight<typename decltype(ground)::vertical_reference, typename Datum::vertical_datum>(
			    lat, lon, height));
		}
	}
}    // namespace coordinates
