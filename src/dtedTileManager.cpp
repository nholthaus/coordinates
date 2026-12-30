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
//--------------------------------------------------------------------------------------------------

#include "dtedTileManager.h"
#include "tileException.h"

#include <cmath>
#include <regex>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <stdexcept>
#include <filesystem>
#include <string>
#include <vector>

using namespace units::literals;

namespace
{
	// Southwest corner of a one-degree cell, indexed from north to south.
	constexpr size_t cellIndex(int south, int west)
	{
		return static_cast<size_t>((89 - south) * 360 + (west + 180));
	}
}

// --------------------------------------------------------------------------------
// 	FUNCTION: instance (public )
// --------------------------------------------------------------------------------
DTEDTileManager& DTEDTileManager::instance()
{
	static DTEDTileManager instance;
	return instance;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: DTEDTileManager (public )
// --------------------------------------------------------------------------------
DTEDTileManager::DTEDTileManager() : DTEDTileManager(resolve_dted_root()) {}

DTEDTileManager::DTEDTileManager(const std::filesystem::path& root) : m_numTiles(0)
{
	// make 360x180 tile grid
	auto tileHeight = tile_type().height();
	auto tileWidth = tile_type().width();

	double height = 180.0_deg / tileHeight;
	double width = 360.0_deg / tileWidth;

	const auto gridSize = static_cast<size_t>(std::ceil(height * width));
	m_tileGrid.resize(gridSize);
	m_tileCache.reserve(gridSize);

	const auto tiles = searchRecursivelyForFiles(root.empty() ? root : std::filesystem::absolute(root), {"dt0", "dt1", "dt2"});

	m_numTiles = tiles.size();

	const std::regex rx(R"(.*[/\\]([WwEe])(\d{1,3})[/\\_]([NnSs])(\d{1,3})\.[Dd][Tt]([0-2]))");

	for (const auto& p : tiles)
	{
		std::smatch m;
		const std::string s = p.generic_string();
		if (!std::regex_match(s, m, rx) || m.size() != 6)
			continue;

		int longitude = std::stoi(m[2].str());
		if (m[1].str() == "W" || m[1].str() == "w")
			longitude = -longitude;

		int latitude = std::stoi(m[4].str());
		if (m[3].str() == "S" || m[3].str() == "s")
			latitude = -latitude;

		// A filename identifies the southwest corner of a one-degree cell.
		if (latitude < -90 || latitude >= 90 || longitude < -180 || longitude >= 180)
			continue;

		const int level = (m[5].str().empty()) ? -1 : (m[5].str()[0] - '0');
		auto& rec = m_tileGrid[cellIndex(latitude, longitude)];

		// Choose the best (highest level) available tile for this 1x1 degree cell.
		if (rec.filePath.empty() || level > rec.level)
		{
			rec.filePath = p;
			rec.level = level;
		}
	}
}

// --------------------------------------------------------------------------------
// 	FUNCTION: ~DTEDTileManager (public )
// --------------------------------------------------------------------------------
DTEDTileManager::~DTEDTileManager()
{

}

// --------------------------------------------------------------------------------
// 	FUNCTION: isLoaded (public )
// --------------------------------------------------------------------------------
bool DTEDTileManager::isLoaded(const units::degrees<>& latitude, const units::degrees<>& longitude) const
{
	const auto cell = cellAt(latitude, longitude);
	if (!cell)
		return false;

	const std::lock_guard lock(m_cacheMutex);
	// A probe must not insert a lazy tile or change eviction order.
	const auto& cache = m_tileCache;
	return cache.count(cell->index) && cache.peek(cell->index).isLoaded();
}

// --------------------------------------------------------------------------------
// 	FUNCTION: sample (public )
// --------------------------------------------------------------------------------
TerrainResult<units::meters<>> DTEDTileManager::sample(const units::degrees<>& latitude, const units::degrees<>& longitude) const
{
	const auto cell = cellAt(latitude, longitude);
	if (!cell)
		return std::unexpected(cell.error());

	try
	{
		// Keep the tile resident throughout lazy loading and interpolation.
		const std::lock_guard lock(m_cacheMutex);
		if (m_tileCache.capacity() == 0)
			return DTEDTile(m_tileGrid[cell->index].filePath).elevation(latitude, cell->longitude);
		return cachedTile(cell->index).elevation(latitude, cell->longitude);
	}
	catch (const TerrainException& e)
	{
		return std::unexpected(e.error());
	}
	catch (const std::runtime_error&)
	{
		// A file was indexed but could not be read as the requested tile.
		return std::unexpected(TerrainError::ReadFailure);
	}
}

// --------------------------------------------------------------------------------
// 	FUNCTION: elevation (public )
// --------------------------------------------------------------------------------
units::meters<> DTEDTileManager::elevation(const units::degrees<>& latitude, const units::degrees<>& longitude) const
{
	const auto height = sample(latitude, longitude);
	if (height)
		return *height;
	if (height.error() == TerrainError::OutsideCoverage)
		return 0.0_m;
	throw TerrainException(height.error());
}

// --------------------------------------------------------------------------------
// 	FUNCTION: tile (public )
// --------------------------------------------------------------------------------
AbstractTile* DTEDTileManager::tile(const units::degrees<>& latitude, const units::degrees<>& longitude) const
{
	const auto cell = cellAt(latitude, longitude);
	if (!cell && cell.error() == TerrainError::InvalidLocation)
		throw tile_out_of_bounds("Invalid DTED location", __FILE__, __LINE__);
	if (!cell)
		throw tile_invalid("The requested DTED tile could not be found", __FILE__, __LINE__);

	const std::lock_guard lock(m_cacheMutex);
	if (m_tileCache.capacity() == 0)
		throw tile_invalid("Cannot borrow a tile when caching is disabled", __FILE__, __LINE__);
	return &cachedTile(cell->index);
}

DTEDTile& DTEDTileManager::cachedTile(size_t index) const
{
	if (!m_tileCache.count(index))
	{
		const auto& path = m_tileGrid[index].filePath;
		if (path.empty() || !std::filesystem::is_regular_file(path))
			throw tile_invalid("The requested DTED tile could not be found", __FILE__, __LINE__);
		m_tileCache.emplace(index, path);
	}

	return m_tileCache.at(index);
}

// --------------------------------------------------------------------------------
// 	FUNCTION: searchRecursivelyForFiles (public )
// --------------------------------------------------------------------------------
std::vector<std::filesystem::path> DTEDTileManager::searchRecursivelyForFiles(
	const std::filesystem::path& rootSearchDir,
	const std::vector<std::string>& extensions)
{
	std::vector<std::filesystem::path> matchingFiles;
	if (rootSearchDir.empty() || !std::filesystem::exists(rootSearchDir))
		return matchingFiles;

	auto toLower = [](std::string v) {
		std::ranges::transform(v, v.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return v;
	};

	std::vector<std::string> extLower;
	extLower.reserve(extensions.size());
	for (const auto& e : extensions)
		extLower.push_back(toLower(e));

	for (const auto& entry : std::filesystem::recursive_directory_iterator(rootSearchDir))
	{
		if (!entry.is_regular_file())
			continue;

		std::string ext = entry.path().extension().string();
		if (!ext.empty() && ext[0] == '.')
			ext.erase(ext.begin());
		ext = toLower(ext);

		if (std::ranges::find(extLower, ext) != extLower.end())
			matchingFiles.push_back(entry.path());
	}

	return matchingFiles;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: exists (public )
// --------------------------------------------------------------------------------
bool DTEDTileManager::exists(const units::degrees<>& latitude, const units::degrees<>& longitude) const
{
	const auto cell = cellAt(latitude, longitude);
	return cell.has_value();
}

// --------------------------------------------------------------------------------
// 	FUNCTION: cellAt (private )
// --------------------------------------------------------------------------------
TerrainResult<DTEDTileManager::Cell> DTEDTileManager::cellAt(units::degrees<> latitude, units::degrees<> longitude) const
{
	if (!(std::abs(latitude.value()) <= 90 && std::abs(longitude.value()) <= 180))
		return std::unexpected(TerrainError::InvalidLocation);

	// The north pole is the final post of N89. Both dateline spellings select W180.
	if (longitude.value() == 180)
		longitude = -180_deg;
	// Floor before shifting the origin so a value just below 180 cannot round into the next row.
	const int south = latitude.value() == 90 ? 89 : static_cast<int>(std::floor(latitude.value()));
	const int west = static_cast<int>(std::floor(longitude.value()));
	const auto index = cellIndex(south, west);
	if (!m_tileGrid[index].filePath.empty())
		return Cell{index, longitude};

	// Adjacent tiles duplicate their edge posts. Only an exact edge or corner can use one.
	const bool onMeridian = longitude.value() == west;
	const bool onParallel = latitude.value() == south && south > -90;
	const int previousWest = west == -180 ? 179 : west - 1;
	const auto previousLongitude = west == -180 ? 180_deg : longitude;
	if (onMeridian && !m_tileGrid[cellIndex(south, previousWest)].filePath.empty())
		return Cell{cellIndex(south, previousWest), previousLongitude};
	if (onParallel && !m_tileGrid[cellIndex(south - 1, west)].filePath.empty())
		return Cell{cellIndex(south - 1, west), longitude};
	if (onMeridian && onParallel && !m_tileGrid[cellIndex(south - 1, previousWest)].filePath.empty())
		return Cell{cellIndex(south - 1, previousWest), previousLongitude};
	return std::unexpected(TerrainError::OutsideCoverage);
}

// --------------------------------------------------------------------------------
// 	FUNCTION: setTileLimit (public )
// --------------------------------------------------------------------------------
void DTEDTileManager::setTileLimit(size_t limit)
{
	const std::lock_guard lock(m_cacheMutex);
	if (limit < m_tileCache.capacity())
	{
		m_tileCache.shrink(limit);
	} 
	else
	{
		m_tileCache.reserve(limit);
	}
}

// --------------------------------------------------------------------------------
// 	FUNCTION: tileLimit (public )
// --------------------------------------------------------------------------------
size_t DTEDTileManager::tileLimit() const
{
	const std::lock_guard lock(m_cacheMutex);
	return m_tileCache.capacity();
}

// --------------------------------------------------------------------------------
// 	FUNCTION: numTiles (public )
// --------------------------------------------------------------------------------
size_t DTEDTileManager::numTiles() const
{
	return m_numTiles;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: numLoadedTiles (public )
// --------------------------------------------------------------------------------
size_t DTEDTileManager::numLoadedTiles() const
{
	const std::lock_guard lock(m_cacheMutex);
	// Callers can load or clear a borrowed tile directly.
	const auto& cache  = m_tileCache;
	size_t      loaded = 0;
	for (const auto& entry : cache)
		if (entry.isLoaded())
			++loaded;
	return loaded;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: maxNumTiles (public )
// --------------------------------------------------------------------------------
size_t DTEDTileManager::maxNumTiles() const
{
	return m_tileGrid.size();
}

// --------------------------------------------------------------------------------
// 	FUNCTION: resolve_dted_root (protected )
// --------------------------------------------------------------------------------
std::filesystem::path DTEDTileManager::resolve_dted_root()
{
	if (const char* env = std::getenv("DTED_ROOT_DIR"))
	{
		if (*env != '\0')
		{
			return std::filesystem::path(env);
		}
	}

	// Portable, standard fallback
	return std::filesystem::current_path();
}
