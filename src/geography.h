// SPDX-License-Identifier: MIT
#ifndef geography_h
#define geography_h

#include "coordinates.h"
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

inline namespace coordinates
{
	/// One point, polyline or explicitly closed ring. Paths in the same feature share an index.
	/// Source altitudes retain their reference mode. Only ellipsoid heights go into LLA.
	struct GeographicPath
	{
		std::vector<LLA>                                    points;
		bool                                                closed{false};
		bool                                                hole{false};
		std::size_t                                         feature{0};
		std::string                                         name;
		std::string                                         altitudeMode;
		std::vector<std::optional<units::length::meters<>>> altitudes;
	};

	/// Local geographic features, loaded once. No parser types leak into caller code.
	class GeographicFeatures
	{
	public:
		[[nodiscard]] const std::vector<GeographicPath>& paths() const
		{
			return m_paths;
		}

	protected:
		explicit GeographicFeatures(std::vector<GeographicPath> paths)
		    : m_paths(std::move(paths))
		{
		}

	private:
		std::vector<GeographicPath> m_paths;
	};

	/// Read RFC 7946 geometry or select features by an exact string property match.
	class GeoJSON : public GeographicFeatures
	{
	public:
		explicit GeoJSON(const std::filesystem::path& file);
		GeoJSON(const std::filesystem::path& file, std::string_view property, std::string_view value);
	};

	/// Local KML placemarks. Network links and external references are never loaded.
	class KML : public GeographicFeatures
	{
	public:
		explicit KML(const std::filesystem::path& file);
	};

	/// GPX waypoints, routes and tracks. Each track segment begins a new path.
	class GPX : public GeographicFeatures
	{
	public:
		explicit GPX(const std::filesystem::path& file);
	};
}    // namespace coordinates

#endif
