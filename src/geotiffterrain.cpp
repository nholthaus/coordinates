// SPDX-License-Identifier: MIT
#include "geotiffterrain.h"

#include <cpl_conv.h>
#include <gdal.h>
#include <gdal_frmts.h>
#include <ogr_srs_api.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <mutex>
#include <string>
#include <string_view>

inline namespace coordinates
{
	namespace terrainDetail
	{
		namespace
		{
			void checkReference(GDALDatasetH dataset, int verticalEPSG, RasterUnit unit, RasterRole role)
			{
				const auto srs = GDALGetSpatialRef(dataset);
				if (!srs || OSRIsProjected(srs))
					throw TerrainException(TerrainError::WrongReference);

				const auto hasCode = [srs](const char* key, std::string_view code)
				{
					const auto name = OSRGetAuthorityName(srs, key);
					const auto id = OSRGetAuthorityCode(srs, key);
					return name && id && std::string_view(name) == "EPSG" && id == code;
				};
				// Only the native NAD83 grid type accepts 4269. Its vertical reference
				// is supplied by the product metadata when the TIFF is 2D.
				const auto horizontal = verticalEPSG == 5703 ? "4269" : "4326";
				const auto type = GDALGetMetadataItem(dataset, "TYPE", nullptr);
				if (role == RasterRole::EGM2008Offset)
				{
					const auto target = GDALGetMetadataItem(dataset, "target_crs_epsg_code", nullptr);
					if (!hasCode(nullptr, "4979") || !target || std::string_view(target) != "3855" ||
					    !type || std::string_view(type) != "VERTICAL_OFFSET_GEOGRAPHIC_TO_VERTICAL")
						throw TerrainException(TerrainError::WrongReference);
					return;
				}
				// An undulation grid contains offsets, never surface elevations.
				if (type && std::string_view(type) == "VERTICAL_OFFSET_GEOGRAPHIC_TO_VERTICAL")
					throw TerrainException(TerrainError::WrongReference);
				if (OSRIsCompound(srs))
				{
					if (!hasCode("GEOGCS", horizontal) || !verticalEPSG || unit != RasterUnit::Meters ||
					    !hasCode("VERT_CS", std::to_string(verticalEPSG)))
						throw TerrainException(TerrainError::WrongReference);
				}
				else if (!OSRIsGeographic(srs) ||
				         !((hasCode(nullptr, horizontal) && OSRGetAxesCount(srs) == 2) ||
				           (!verticalEPSG && unit == RasterUnit::Meters && hasCode(nullptr, "4979"))))
					throw TerrainException(TerrainError::WrongReference);
			}

			bool matchesUnit(std::string_view name, RasterUnit unit)
			{
				if (name.empty())
					return true;
				if (unit == RasterUnit::Meters)
					return name == "m" || name == "metre" || name == "meter" || name == "metres" || name == "meters";
				return name == "ft" || name == "foot" || name == "feet";
			}

			// Snap roundoff at a post before choosing neighbours. A zero-weight no-data
			// sample next to an exact post must have no effect on the answer.
			double pixel(double position, double origin, double step)
			{
				const double index = (position - origin) / step;
				const double nearest = std::round(index);
				const double tolerance = 8 * std::numeric_limits<double>::epsilon() *
				                         std::max({1., std::abs(position), std::abs(origin)}) / std::abs(step);
				return std::abs(index - nearest) <= tolerance ? nearest : index;
			}

			double interpolate(const std::array<double, 4>& samples, int width, int height, double dx, double dy)
			{
				const auto across = [&](int start) { return std::lerp(samples[start], samples[start + width - 1], dx); };
				return std::lerp(across(0), across((height - 1) * width), dy);
			}
		}

		struct Raster::Dataset
		{
			std::unique_ptr<void, decltype(&GDALClose)> handle{nullptr, GDALClose};
			GDALRasterBandH band = nullptr;
			GDALRasterBandH mask = nullptr;
			GeoTIFFGrid grid{};
			mutable std::mutex mutex;

			Dataset(const std::filesystem::path& file, int verticalEPSG, RasterUnit unit, std::optional<double> noData,
			        RasterRole role = RasterRole::Elevation)
			{
				std::error_code error;
				if (!std::filesystem::is_regular_file(file, error))
					throw TerrainException(TerrainError::ReadFailure);

				static std::once_flag registerDriver;
				std::call_once(registerDriver, GDALRegister_GTiff);
				// Scoped to this thread. Preserve compound vertical references in GeoTIFF 1.0
				// and request GDAL's normalized corner transform for both registration modes.
				const CPLConfigOptionSetter compound("GTIFF_REPORT_COMPD_CS", "YES", false);
				const CPLConfigOptionSetter point("GTIFF_POINT_GEO_IGNORE", "NO", false);
				const char* drivers[] = {"GTiff", nullptr};
				const char* options[] = {"GEOREF_SOURCES=INTERNAL", nullptr};
				const auto path = file.u8string();
				handle.reset(GDALOpenEx(reinterpret_cast<const char*>(path.c_str()), GDAL_OF_RASTER | GDAL_OF_READONLY,
				                        drivers, options, nullptr));
				if (!handle || GDALGetRasterCount(handle.get()) != 1)
					throw TerrainException(TerrainError::ReadFailure);
				checkReference(handle.get(), verticalEPSG, unit, role);

				double transform[6]{};
				const auto registration = GDALGetMetadataItem(handle.get(), "AREA_OR_POINT", nullptr);
				if (!registration || !(std::string_view(registration) == "Point" || std::string_view(registration) == "Area") ||
				    GDALGetGeoTransform(handle.get(), transform) != CE_None || transform[2] != 0 || transform[4] != 0)
					throw TerrainException(TerrainError::WrongReference);
				const bool pointRegistered = std::string_view(registration) == "Point";

				const int columns = GDALGetRasterXSize(handle.get()), rows = GDALGetRasterYSize(handle.get());
				const double dx = transform[1], dy = -transform[5];
				const double west = transform[0] + dx / 2, north = transform[3] - dy / 2;
				// Coordinates are in degrees. Do not infer wraps, polar extensions or flipped axes.
				constexpr double epsilon = 1e-11;
				if (!(columns > 0 && rows > 0 && dx > epsilon && dy > epsilon &&
				      west >= -180 - epsilon && west + (columns - 1) * dx <= 180 + epsilon &&
				      north <= 90 + epsilon && north - (rows - 1) * dy >= -90 - epsilon))
					throw TerrainException(TerrainError::WrongReference);

				band = GDALGetRasterBand(handle.get(), 1);
				const auto type = GDALGetRasterDataType(band);
				if (GDALDataTypeIsComplex(type) || type == GDT_UInt64 || type == GDT_Int64 || GDALGetRasterColorTable(band))
					throw TerrainException(TerrainError::ReadFailure);
				if (!matchesUnit(GDALGetRasterUnitType(band), unit))
					throw TerrainException(TerrainError::WrongReference);
				int present = 0;
				// Compare an explicitly supplied decimal sentinel in the band's own precision.
				const auto native = [type](double value) { return type == GDT_Float32 ? static_cast<float>(value) : value; };
				if (noData)
					noData = native(*noData);
				const double fill = native(GDALGetRasterNoDataValue(band, &present));
				if (present)
				{
					if (noData && *noData != fill && !(std::isnan(fill) && std::isnan(*noData)))
						throw TerrainException(TerrainError::WrongReference);
					noData = fill;
				}
				const double scale = GDALGetRasterScale(band, nullptr);
				const double offset = GDALGetRasterOffset(band, nullptr);
				if (role == RasterRole::EGM2008Offset &&
				    (!pointRegistered || columns != 8640 || rows != 4321 ||
				     std::abs(west + 180) > epsilon || std::abs(north - 90) > epsilon ||
				     std::abs(dx - 1. / 24) > epsilon || std::abs(dy - 1. / 24) > epsilon ||
				     type != GDT_Float32 || scale != 1 || offset != 0 ||
				     std::string_view(GDALGetDescription(band)) != "geoid_undulation" ||
				     std::string_view(GDALGetRasterUnitType(band)).empty()))
					throw TerrainException(TerrainError::WrongReference);
				if (!std::isfinite(scale) || !std::isfinite(offset))
					throw TerrainException(TerrainError::ReadFailure);
				if (!(GDALGetMaskFlags(band) & GMF_ALL_VALID))
				{
					mask = GDALGetMaskBand(band);
					if (!mask)
						throw TerrainException(TerrainError::ReadFailure);
				}
				grid = {file, columns, rows, angles::Latitude(degrees<>(north)), angles::Longitude(degrees<>(west)),
				        degrees<>(dx), degrees<>(dy), pointRegistered, unit, scale, offset, noData};
			}
		};

		Raster::Raster(const std::filesystem::path& file, int verticalEPSG, RasterUnit unit, std::optional<double> noData)
		    : m_dataset(std::make_shared<Dataset>(file, verticalEPSG, unit, noData)) {}

		Raster::Raster(const std::filesystem::path& file, RasterRole role)
		    : m_dataset(std::make_shared<Dataset>(file, 3855, RasterUnit::Meters, std::nullopt, role)) {}

		const GeoTIFFGrid& Raster::grid() const noexcept { return m_dataset->grid; }

		TerrainResult<meters<>> Raster::sample(angles::Latitude lat, angles::Longitude lon) const
		{
			const auto& data = *m_dataset;
			const auto& g = data.grid;
			double x = pixel(lon.raw(), g.west.raw(), g.longitudeStep.value());
			const double y = pixel(lat.raw(), g.north.raw(), -g.latitudeStep.value());
			if (lon.raw() == -180 && x < 0)
				x = pixel(180, g.west.raw(), g.longitudeStep.value());
			if (!(x >= 0 && x <= g.columns - 1 && y >= 0 && y <= g.rows - 1))
				return std::unexpected(TerrainError::OutsideCoverage);
			return read(x, y);
		}

		TerrainResult<meters<>> Raster::read(double x, double y) const
		{
			const auto& data = *m_dataset;
			const auto& g = data.grid;
			const int col = static_cast<int>(x), row = static_cast<int>(y);
			const int width = x == col ? 1 : 2, height = y == row ? 1 : 2;
			std::array<double, 4> samples{};
			std::array<unsigned char, 4> valid{};
			{
				// GDAL owns the block cache. Serialize reads of this handle, including from copies.
				const std::lock_guard lock(data.mutex);
				if (GDALRasterIO(data.band, GF_Read, col, row, width, height, samples.data(), width, height, GDT_Float64, 0, 0) != CE_None ||
				    (data.mask && GDALRasterIO(data.mask, GF_Read, col, row, width, height, valid.data(), width, height, GDT_Byte, 0, 0) != CE_None))
					return std::unexpected(TerrainError::ReadFailure);
			}
			for (std::size_t i = 0; i < static_cast<std::size_t>(width * height); ++i)
			{
				if ((data.mask && !valid[i]) || (g.noData && (samples[i] == *g.noData ||
				    (std::isnan(samples[i]) && std::isnan(*g.noData)))))
					return std::unexpected(TerrainError::NoData);
				if (!std::isfinite(samples[i]))
					return std::unexpected(TerrainError::ReadFailure);
			}
			const double raw = interpolate(samples, width, height, x - col, y - row);
			const double value = raw * g.scale + g.offset;
			if (!std::isfinite(value))
				return std::unexpected(TerrainError::ReadFailure);
			return g.unit == RasterUnit::Meters ? meters<>(value) : meters<>(units::length::feet<>(value));
		}

		RasterSet::RasterSet(std::span<const std::filesystem::path> files, int verticalEPSG, RasterUnit unit,
		                     std::optional<double> noData)
		    : m_west(180), m_north(-90)
		{
			if (files.empty())
				throw TerrainException(TerrainError::OutsideCoverage);
			m_tiles.reserve(files.size());
			for (const auto& file : files)
			{
				const auto& tile = m_tiles.emplace_back(Tile{Raster(file, verticalEPSG, unit, noData), 0, 0});
				m_west = std::min(m_west, tile.source.grid().west.raw());
				m_north = std::max(m_north, tile.source.grid().north.raw());
			}
			if (m_tiles.size() == 1)
				return;

			const auto& g = grid(0);
			// The last and first columns can be neighbours at the antimeridian
			// only when a full revolution is an integral number of steps.
			const double period = pixel(360, 0, g.longitudeStep.value());
			if (period == std::round(period))
				m_period = period;
			for (auto& tile : m_tiles)
			{
				const auto& t = tile.source.grid();
				tile.column = pixel(t.west.raw(), m_west, g.longitudeStep.value());
				tile.row = pixel(t.north.raw(), m_north, -g.latitudeStep.value());
				if (t.pointRegistered != g.pointRegistered || t.longitudeStep.value() != g.longitudeStep.value() ||
				    t.latitudeStep.value() != g.latitudeStep.value() || tile.column != std::round(tile.column) ||
				    tile.row != std::round(tile.row) || (m_period > 0 && tile.column + t.columns > m_period))
					throw TerrainException(TerrainError::WrongReference);

				// Each sample has exactly one owner. Never resolve competing posts by file order.
				for (const auto& other : m_tiles)
				{
					if (&tile == &other)
						break;
					const auto& u = other.source.grid();
					if (tile.column < other.column + u.columns && other.column < tile.column + t.columns &&
					    tile.row < other.row + u.rows && other.row < tile.row + t.rows)
						throw TerrainException(TerrainError::WrongReference);
				}
			}
		}

		TerrainResult<meters<>> RasterSet::sample(angles::Latitude lat, angles::Longitude lon) const
		{
			if (m_tiles.size() == 1)
				return m_tiles.front().source.sample(lat, lon);

			const auto& g = grid(0);
			double x = pixel(lon.raw(), m_west, g.longitudeStep.value());
			const double y = pixel(lat.raw(), m_north, -g.latitudeStep.value());
			if (x < 0 && (m_period > 0 || lon.raw() == -180))
				x = pixel(lon.raw() + 360, m_west, g.longitudeStep.value());

			const auto owner = [&](double col, double row) -> const Tile*
			{
				for (const auto& tile : m_tiles)
				{
					const auto& t = tile.source.grid();
					if (col >= tile.column && col < tile.column + t.columns && row >= tile.row && row < tile.row + t.rows)
						return &tile;
				}
				return nullptr;
			};
			const double col = std::floor(x), row = std::floor(y);
			const auto first = owner(col, row);
			if (!first)
				return std::unexpected(TerrainError::OutsideCoverage);
			const auto& t = first->source.grid();
			if (x - first->column <= t.columns - 1 && y - first->row <= t.rows - 1)
				return first->source.read(x - first->column, y - first->row);

			// Across a seam, apply each file's mask, fill, scale and offset to its
			// own contributing posts before interpolating their heights in metres.
			const int width = x == col ? 1 : 2, height = y == row ? 1 : 2;
			std::array<double, 4> samples{};
			for (int j = 0; j < height; ++j)
				for (int i = 0; i < width; ++i)
				{
					const double column = col + i == m_period ? 0 : col + i;
					const auto tile = owner(column, row + j);
					if (!tile)
						return std::unexpected(TerrainError::OutsideCoverage);
					const auto h = tile->source.read(column - tile->column, row + j - tile->row);
					if (!h)
						return std::unexpected(h.error());
					samples[j * width + i] = h->value();
				}
			return meters<>(interpolate(samples, width, height, x - col, y - row));
		}
	}

	TerrainResult<meters<>> geoids::EGM2008::undulation(angles::Latitude lat, angles::Longitude lon) const
	{
		if (!(lat.raw() >= -90 && lat.raw() <= 90 && lon.raw() >= -180 && lon.raw() <= 180))
			return std::unexpected(TerrainError::InvalidLocation);
		if (!m_grid)
			return std::unexpected(TerrainError::ConversionUnavailable);

		// The global grid has one post at the antimeridian. Interpolate the final
		// interval to the first column, without extrapolating any regional DEM.
		if (lon.raw() == 180)
			lon = angles::Longitude(-180_deg);
		const double step = m_grid->grid().longitudeStep.value();
		const double east = 180 - step;
		if (lon.raw() <= east)
			return m_grid->sample(lat, lon);
		const auto last = m_grid->sample(lat, angles::Longitude(degrees<>(east)));
		if (!last)
			return std::unexpected(last.error());
		const auto first = m_grid->sample(lat, angles::Longitude(-180_deg));
		if (!first)
			return std::unexpected(first.error());
		return meters<>(std::lerp(last->value(), first->value(), (lon.raw() - east) / step));
	}

	TerrainResult<heights::Ellipsoidal> geoids::EGM2008::ellipsoidal(
	    angles::Latitude lat, angles::Longitude lon, heights::Orthometric height) const
	{
		const auto n = undulation(lat, lon);
		if (!n)
			return std::unexpected(n.error());
		if (!std::isfinite(height.raw()))
			return std::unexpected(TerrainError::InvalidLocation);
		return heights::Ellipsoidal(height.to<meters<>>() + *n);
	}

	TerrainResult<heights::Orthometric> geoids::EGM2008::orthometric(
	    angles::Latitude lat, angles::Longitude lon, heights::Ellipsoidal height) const
	{
		const auto n = undulation(lat, lon);
		if (!n)
			return std::unexpected(n.error());
		if (!std::isfinite(height.raw()))
			return std::unexpected(TerrainError::InvalidLocation);
		return heights::Orthometric(height.to<meters<>>() - *n);
	}
}
