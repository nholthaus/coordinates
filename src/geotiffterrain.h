// SPDX-License-Identifier: MIT
#pragma once

#include "terrain.h"

#include <filesystem>
#include <initializer_list>
#include <memory>
#include <optional>
#include <span>
#include <vector>

inline namespace coordinates
{
	enum class RasterUnit { Meters, Feet };

	/// The first sample is the northwest post or pixel centre. Both steps are positive.
	struct GeoTIFFGrid
	{
		std::filesystem::path file;
		int columns, rows;
		angles::Latitude north;
		angles::Longitude west;
		degrees<> longitudeStep, latitudeStep;
		bool pointRegistered;
		RasterUnit unit;
		double scale, offset;
		std::optional<double> noData;
	};

	namespace terrainDetail
	{
		enum class RasterRole { Elevation, EGM2008Offset };

		class Raster
		{
		public:
			Raster(const std::filesystem::path& file, int verticalEPSG, RasterUnit unit, std::optional<double> noData);
			Raster(const std::filesystem::path& file, RasterRole role);
			[[nodiscard]] const GeoTIFFGrid& grid() const noexcept;
			[[nodiscard]] TerrainResult<meters<>> sample(angles::Latitude lat, angles::Longitude lon) const;

		private:
			friend class RasterSet;
			[[nodiscard]] TerrainResult<meters<>> read(double x, double y) const;
			struct Dataset;
			std::shared_ptr<const Dataset> m_dataset;
		};

		class RasterSet
		{
		public:
			RasterSet(std::span<const std::filesystem::path> files, int verticalEPSG, RasterUnit unit, std::optional<double> noData);
			[[nodiscard]] const GeoTIFFGrid& grid(std::size_t i) const { return m_tiles.at(i).source.grid(); }
			[[nodiscard]] TerrainResult<meters<>> sample(angles::Latitude lat, angles::Longitude lon) const;

		private:
			struct Tile
			{
				Raster source;
				double column, row;
			};
			std::vector<Tile> m_tiles;
			double m_west, m_north, m_period = 0;
		};
	}

	namespace geoids
	{
		/// EGM2008 heights remain usable without a grid. Supply the local PROJ
		/// us_nga_egm08_25.tif file for conversions to and from WGS84.
		class EGM2008
		{
		public:
			using reference_ellipsoid = ellipsoids::WGS84;
			using height_type = heights::Orthometric;

			EGM2008() = default;
			explicit EGM2008(const std::filesystem::path& file)
			    : m_grid(std::in_place, file, terrainDetail::RasterRole::EGM2008Offset) {}

			[[nodiscard]] TerrainResult<meters<>> undulation(angles::Latitude lat, angles::Longitude lon) const;
			[[nodiscard]] TerrainResult<heights::Ellipsoidal> ellipsoidal(
			    angles::Latitude lat, angles::Longitude lon, heights::Orthometric height) const;
			[[nodiscard]] TerrainResult<heights::Orthometric> orthometric(
			    angles::Latitude lat, angles::Longitude lon, heights::Ellipsoidal height) const;

		private:
			std::optional<terrainDetail::Raster> m_grid;
		};
	}

	/// One or more aligned north-up geographic elevation grids. Declare the horizontal and vertical references,
	/// surface and band units from the product specification, including when the TIFF omits them.
	template<class Horizontal, class Vertical, TerrainSurface Surface>
	    requires terrainDetail::nativeNAD83<Horizontal, Vertical> ||
	             ((std::same_as<Horizontal, horizontalDatums::WGS84_G1150> ||
	               std::same_as<Horizontal, horizontalDatums::WGS84_G1674> ||
	               std::same_as<Horizontal, horizontalDatums::WGS84_G2296>) &&
	              (std::same_as<Vertical, ellipsoids::WGS84> || std::same_as<Vertical, geoids::EGM96> ||
	               std::same_as<Vertical, geoids::EGM2008>))
	class GeoTIFF
	{
		using Reading = Elevation<Horizontal, Vertical, Surface>;
		static constexpr int verticalEPSG = std::same_as<Vertical, geoids::EGM2008> ? 3855 :
		                                    std::same_as<Vertical, geoids::EGM96> ? 5773 :
		                                    std::same_as<Vertical, terrainReferences::NAVD88> ? 5703 : 0;

	public:
		explicit GeoTIFF(const std::filesystem::path& file, RasterUnit unit, std::optional<double> noData = {})
		    : GeoTIFF(std::span(&file, 1), unit, noData) {}

		explicit GeoTIFF(std::initializer_list<std::filesystem::path> files, RasterUnit unit, std::optional<double> noData = {})
		    : GeoTIFF(std::span(files), unit, noData) {}

		explicit GeoTIFF(std::span<const std::filesystem::path> files, RasterUnit unit, std::optional<double> noData = {})
		    : m_raster(std::make_shared<terrainDetail::RasterSet>(files, verticalEPSG, unit, noData)) {}

		[[nodiscard]] const GeoTIFFGrid& grid() const noexcept { return m_raster->grid(0); }
		[[nodiscard]] const GeoTIFFGrid& grid(std::size_t i) const { return m_raster->grid(i); }

		[[nodiscard]] TerrainResult<Reading> sample(angles::Latitude lat, angles::Longitude lon) const
		{
			const auto height = m_raster->sample(lat, lon);
			if (!height)
				return std::unexpected(height.error());
			return Reading{*height};
		}

	private:
		std::shared_ptr<const terrainDetail::RasterSet> m_raster;
	};

	/// USGS seamless DEMs documented as geographic NAD83 with NAVD88 elevations in metres.
	class USGS3DEP : public GeoTIFF<terrainReferences::NAD83, terrainReferences::NAVD88, TerrainSurface::Ground>
	{
	public:
		explicit USGS3DEP(const std::filesystem::path& file)
		    : GeoTIFF(file, RasterUnit::Meters)
		{
			if (grid().pointRegistered || !grid().noData)
				throw TerrainException(TerrainError::WrongReference);
		}
	};

	/// Copernicus GLO-30 and GLO-90 surface posts, including buildings and vegetation.
	class CopernicusDEM : public GeoTIFF<horizontalDatums::WGS84_G1150, geoids::EGM2008, TerrainSurface::TopSurface>
	{
	public:
		explicit CopernicusDEM(const std::filesystem::path& file)
		    : CopernicusDEM(std::span(&file, 1)) {}

		explicit CopernicusDEM(std::initializer_list<std::filesystem::path> files)
		    : CopernicusDEM(std::span(files)) {}

		explicit CopernicusDEM(std::span<const std::filesystem::path> files)
		    : GeoTIFF(files, RasterUnit::Meters)
		{
			if (!grid().pointRegistered)
				throw TerrainException(TerrainError::WrongReference);
		}
	};
}
