// SPDX-License-Identifier: MIT
#pragma once

#include "terrain.h"

#include <filesystem>
#include <memory>
#include <optional>

inline namespace coordinates
{
	namespace geoids
	{
		/// Native EGM2008 heights only. This tag supplies no undulation model.
		struct EGM2008
		{
			using reference_ellipsoid = ellipsoids::WGS84;
			using height_type = heights::Orthometric;
		};
	}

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
		class Raster
		{
		public:
			Raster(const std::filesystem::path& file, int verticalEPSG, RasterUnit unit, std::optional<double> noData);
			[[nodiscard]] const GeoTIFFGrid& grid() const noexcept;
			[[nodiscard]] TerrainResult<meters<>> sample(angles::Latitude lat, angles::Longitude lon) const;

		private:
			struct Dataset;
			std::shared_ptr<const Dataset> m_dataset;
		};
	}

	/// One local north-up WGS84 elevation grid. Declare the realization, vertical reference,
	/// surface and band units from the product specification, including when the TIFF omits them.
	template<class Horizontal, class Vertical, TerrainSurface Surface>
	    requires (std::same_as<Horizontal, horizontalDatums::WGS84_G1150> ||
	              std::same_as<Horizontal, horizontalDatums::WGS84_G1674> ||
	              std::same_as<Horizontal, horizontalDatums::WGS84_G2296>) &&
	             (std::same_as<Vertical, ellipsoids::WGS84> || std::same_as<Vertical, geoids::EGM96> ||
	              std::same_as<Vertical, geoids::EGM2008>)
	class GeoTIFF
	{
		using Reading = Elevation<Horizontal, Vertical, Surface>;
		static constexpr int verticalEPSG = std::same_as<Vertical, geoids::EGM2008> ? 3855 :
		                                    std::same_as<Vertical, geoids::EGM96> ? 5773 : 0;

	public:
		explicit GeoTIFF(const std::filesystem::path& file, RasterUnit unit, std::optional<double> noData = {})
		    : m_raster(file, verticalEPSG, unit, noData) {}

		[[nodiscard]] const GeoTIFFGrid& grid() const noexcept { return m_raster.grid(); }

		[[nodiscard]] TerrainResult<Reading> sample(angles::Latitude lat, angles::Longitude lon) const
		{
			const auto height = m_raster.sample(lat, lon);
			if (!height)
				return std::unexpected(height.error());
			return Reading{*height};
		}

	private:
		terrainDetail::Raster m_raster;
	};

	/// Copernicus GLO-30 and GLO-90 surface posts, including buildings and vegetation.
	class CopernicusDEM : public GeoTIFF<horizontalDatums::WGS84_G1150, geoids::EGM2008, TerrainSurface::TopSurface>
	{
	public:
		explicit CopernicusDEM(const std::filesystem::path& file)
		    : GeoTIFF(file, RasterUnit::Meters)
		{
			if (!grid().pointRegistered)
				throw TerrainException(TerrainError::WrongReference);
		}
	};
}
