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
			void checkReference(GDALDatasetH dataset, int verticalEPSG, RasterUnit unit)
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
				if (OSRIsCompound(srs))
				{
					if (!hasCode("GEOGCS", "4326") || !verticalEPSG || unit != RasterUnit::Meters ||
					    !hasCode("VERT_CS", std::to_string(verticalEPSG)))
						throw TerrainException(TerrainError::WrongReference);
				}
				else if (!OSRIsGeographic(srs) ||
				         !((hasCode(nullptr, "4326") && OSRGetAxesCount(srs) == 2) ||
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
		}

		struct Raster::Dataset
		{
			std::unique_ptr<void, decltype(&GDALClose)> handle{nullptr, GDALClose};
			GDALRasterBandH band = nullptr;
			GDALRasterBandH mask = nullptr;
			GeoTIFFGrid grid{};
			mutable std::mutex mutex;

			Dataset(const std::filesystem::path& file, int verticalEPSG, RasterUnit unit, std::optional<double> noData)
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
				checkReference(handle.get(), verticalEPSG, unit);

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
			const auto across = [&](int start) { return std::lerp(samples[start], samples[start + width - 1], x - col); };
			const double raw = std::lerp(across(0), across((height - 1) * width), y - row);
			const double value = raw * g.scale + g.offset;
			if (!std::isfinite(value))
				return std::unexpected(TerrainError::ReadFailure);
			return g.unit == RasterUnit::Meters ? meters<>(value) : meters<>(units::length::feet<>(value));
		}
	}
}
