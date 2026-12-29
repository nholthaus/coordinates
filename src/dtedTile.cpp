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

#include "dtedTile.h"
#include "dtedRawFileContents.h"
#include "tileException.h"

#include <interpolate.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>

#include <limits>

using namespace units::literals;
using namespace units::length;
using namespace units::angle;

// --------------------------------------------------------------------------------
// 	FUNCTION: DTEDTile (public )
// --------------------------------------------------------------------------------
DTEDTile::DTEDTile(std::filesystem::path filePath /*= {}*/) :
	m_filePath(std::move(filePath))
{

}

// --------------------------------------------------------------------------------
// 	FUNCTION: DTEDTile (public )
// --------------------------------------------------------------------------------
DTEDTile::DTEDTile(std::string path) :
	DTEDTile(std::filesystem::path(std::move(path)))
{

}

// --------------------------------------------------------------------------------
// 	FUNCTION: DTEDTile (public )
// --------------------------------------------------------------------------------
DTEDTile::DTEDTile(const char* path) :
	DTEDTile(path ? std::string(path) : std::string())
{

}

// --------------------------------------------------------------------------------
// 	FUNCTION: tileMetadata (public )
// --------------------------------------------------------------------------------
TileMetadata DTEDTile::metadata() const
{
	if (!isLoaded())
	{
		if (!load())
			throw tile_exception("failed to load tile.", __FILE__, __LINE__);
	}
	return m_metadata;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: isInMemory (public )
// --------------------------------------------------------------------------------
bool DTEDTile::isLoaded() const
{
	return !m_data.empty();
}

// --------------------------------------------------------------------------------
// 	FUNCTION: load ()
// --------------------------------------------------------------------------------
bool DTEDTile::load() const
{
	m_data.clear();
	if (m_filePath.empty())
		throw tile_invalid("Tile path is empty.", __FILE__, __LINE__);

	// Open the DTED file and read it into memory
	if (!std::filesystem::exists(m_filePath))
		throw tile_invalid("Tile \"" + m_filePath.string() + "\" does not exist.", __FILE__, __LINE__);

	std::ifstream dtedFile(m_filePath, std::ios::binary);
	if (!dtedFile)
		throw tile_invalid("Tile \"" + m_filePath.string() + "\" could not be opened.", __FILE__, __LINE__);

	dtedFile.seekg(0, std::ios::end);
	const std::streamsize fileSize = dtedFile.tellg();
	using Header = DTEDRawFileContents<1, 1>;
	constexpr auto headerSize = offsetof(Header, dataRecord);
	Header header;
	dtedFile.seekg(0, std::ios::beg);
	if (fileSize < static_cast<std::streamsize>(headerSize) || !dtedFile.read(reinterpret_cast<char*>(&header), headerSize))
		throw tile_exception("Incomplete DTED header.", __FILE__, __LINE__);

	const auto& uhl = header.userHeaderLabel;
	const auto& dsi = header.dataSetIndentificationRecord;
	if (std::string_view(uhl.UHL, 3) != "UHL" || std::string_view(dsi.DSI, 3) != "DSI")
		throw tile_exception("Invalid DTED header.", __FILE__, __LINE__);

	// Counts and intervals are fixed-width decimal fields, sometimes padded with spaces.
	const auto number = [](const char (&field)[4]) -> size_t
	{
		std::string_view text(field, sizeof(field));
		while (!text.empty() && text.front() == ' ')
			text.remove_prefix(1);
		while (!text.empty() && text.back() == ' ')
			text.remove_suffix(1);

		size_t value = 0;
		const auto end = text.data() + text.size();
		const auto [ptr, error] = std::from_chars(text.data(), end, value);
		if (error != std::errc{} || ptr != end)
			throw tile_exception("Invalid DTED grid field.", __FILE__, __LINE__);
		return value;
	};

	const auto rows = number(dsi.numLatitudeLines);
	const auto columns = number(dsi.numLongitudeLines);
	// A full one-degree grid spans 36000 tenths of an arcsecond along each axis.
	if (rows < 2 || columns < 2 || rows != number(uhl.numLatitudeLines) || columns != number(uhl.numLongitudeLines) ||
	    number(uhl.latitudeDataInterval) != number(dsi.latitudeInterval) || number(uhl.longitudeDataInterval) != number(dsi.longitudeInterval) ||
	    (rows - 1) * number(dsi.latitudeInterval) != 36000 || (columns - 1) * number(dsi.longitudeInterval) != 36000)
		throw tile_exception("Inconsistent DTED grid dimensions.", __FILE__, __LINE__);

	const auto recordSize = sizeof(Header::DataRecord) + (rows - 1) * sizeof(int16_t);
	if (fileSize != static_cast<std::streamsize>(headerSize + columns * recordSize))
		throw tile_exception("DTED file size does not match its grid dimensions.", __FILE__, __LINE__);

	m_metadata.setSouthwestLatitude(decimalDegreeFromDtedDegree(dsi.latitideOfSWCorner, sizeof(dsi.latitideOfSWCorner)));
	m_metadata.setSouthwestLongitude(decimalDegreeFromDtedDegree(dsi.longitudeOfSWCorner, sizeof(dsi.longitudeOfSWCorner)));
	m_metadata.setNortheastLatitude(decimalDegreeFromDtedDegree(dsi.latitideOfNECorner, sizeof(dsi.latitideOfNECorner)));
	m_metadata.setNortheastLongitude(decimalDegreeFromDtedDegree(dsi.longitudeOfNECorner, sizeof(dsi.longitudeOfNECorner)));
	if (m_metadata.northeastLatitude() - m_metadata.southwestLatitude() != height() ||
	    m_metadata.northeastLongitude() - m_metadata.southwestLongitude() != width())
		throw tile_exception("Invalid DTED tile extent.", __FILE__, __LINE__);
	m_metadata.setFilePath(m_filePath.string());
	m_metadata.setDataType(std::string(dsi.nimaSeriesDesignator, sizeof(dsi.nimaSeriesDesignator)));
	m_metadata.setLatitudeResolution(decimalDegreeFromDtedTenthsec(dsi.latitudeInterval, sizeof(dsi.latitudeInterval)));
	m_metadata.setLongitudeResolution(decimalDegreeFromDtedTenthsec(dsi.longitudeInterval, sizeof(dsi.longitudeInterval)));
	m_metadata.setNumLatitudeLines(rows);
	m_metadata.setNumLongitudeLines(columns);

	// Publish the cache only once every advertised record has been read.
	std::vector<std::byte> data(static_cast<size_t>(fileSize));
	std::memcpy(data.data(), &header, headerSize);
	if (!dtedFile.read(reinterpret_cast<char*>(data.data() + headerSize), fileSize - static_cast<std::streamsize>(headerSize)))
		throw tile_exception("Incomplete DTED data records.", __FILE__, __LINE__);
	m_data = std::move(data);

	return true;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: clear ()
// --------------------------------------------------------------------------------
bool DTEDTile::clear() const
{
	// this frees all memory
	m_data.clear();
	return true;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: elevation (public )
// --------------------------------------------------------------------------------
meters<> DTEDTile::elevation(const degrees<>& latitude, const degrees<>& longitude) const
{
	if (!isLoaded())
	{
		if (!load())
			throw tile_exception("failed to load DTED tile", __FILE__, __LINE__);
	}

	// check tile in bounds
	if (!(latitude >= m_metadata.southwestLatitude() && latitude <= m_metadata.northeastLatitude() &&
		longitude >= m_metadata.southwestLongitude() && longitude <= m_metadata.northeastLongitude()))
	{
		auto fmt = [](double v) -> std::string
		{
			std::ostringstream oss;
			oss.setf(std::ios::fixed);
			oss.precision(10);
			oss << v;
			return oss.str();
		};

		throw tile_out_of_bounds(
			"Coordinate (" + fmt(latitude.to<double>()) + ',' + fmt(longitude.to<double>()) +
			") is out of bounds of the tile with SW Corner at (" + fmt(m_metadata.southwestLatitude().to<double>()) + ',' +
			fmt(m_metadata.southwestLongitude().to<double>()) + ") and NW Corner at (" +
			fmt(m_metadata.northeastLatitude().to<double>()) + ',' +
			fmt(m_metadata.northeastLongitude().to<double>()) + ").",
			__FILE__, __LINE__);
	}

	// Subtracting a large origin in degrees can put an exact post just off its
	// grid line. Bound that round-off in post units before selecting neighbours.
	const auto gridIndex = [](degrees<> coordinate, degrees<> origin, degrees<> interval)
	{
		const double index = (coordinate - origin) / interval;
		const double nearest = std::round(index);
		const double tolerance = 4 * std::numeric_limits<double>::epsilon() *
		                         std::max(1.0, std::abs(coordinate.value())) / interval.value();
		return std::abs(index - nearest) <= tolerance ? nearest : index;
	};
	const double latX = gridIndex(latitude, m_metadata.southwestLatitude(), m_metadata.latitudeResolution());
	const double lonY = gridIndex(longitude, m_metadata.southwestLongitude(), m_metadata.longitudeResolution());
	const int latIndex = static_cast<int>(latX);
	const int lonIndex = static_cast<int>(lonY);
	const double xVal = latX - latIndex;
	const double yVal = lonY - lonIndex;

	// At a grid line the cubic reduces to its central post on that axis. Do
	// not read void neighbours whose weight is zero. Repeat posts at edges.
	interpolationMatrix<double> elevationSurface{};
	constexpr int dimension = static_cast<int>(elevationSurface.size());
	for (int i = 0; i < dimension; ++i)
	{
		if (xVal == 0 && i != 1)
			continue;
		const int row = std::clamp(latIndex + i - 1, 0, static_cast<int>(m_metadata.numLatitudeLines()) - 1);
		for (int j = 0; j < dimension; ++j)
		{
			if (yVal == 0 && j != 1)
				continue;
			const int column = std::clamp(lonIndex + j - 1, 0, static_cast<int>(m_metadata.numLongitudeLines()) - 1);
			elevationSurface[i][j] = elevationFromIndex(row, column);
		}
	}

	return meters(bicubicInterpolate(elevationSurface, xVal, yVal));
}

// --------------------------------------------------------------------------------
// 	FUNCTION: width ()
// --------------------------------------------------------------------------------
degrees<> DTEDTile::width() const
{
	return 1_deg;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: height ()
// --------------------------------------------------------------------------------
degrees<> DTEDTile::height() const
{
	return 1_deg;
}

// --------------------------------------------------------------------------------
// 	FUNCTION: elevation (public )
// --------------------------------------------------------------------------------
meters<> DTEDTile::elevation(size_t latitudeIndex, size_t longitudeIndex) const
{
	if (!isLoaded())
	{
		if (!load())
			throw tile_exception("failed to load DTED tile", __FILE__, __LINE__);
	}

	// check tile in bounds
	if (latitudeIndex >= m_metadata.numLatitudeLines() || longitudeIndex >= m_metadata.numLongitudeLines())
	{
		auto fmt = [](double v) -> std::string
		{
			std::ostringstream oss;
			oss.setf(std::ios::fixed);
			oss.precision(10);
			oss << v;
			return oss.str();
		};

		throw tile_out_of_bounds(
			"Index (" + std::to_string(latitudeIndex) + ',' + std::to_string(longitudeIndex) +
			") is out of bounds of the tile with SW Corner at (" + fmt(m_metadata.southwestLatitude().to<double>()) + ',' +
			fmt(m_metadata.southwestLongitude().to<double>()) + ") and NW Corner at (" +
			fmt(m_metadata.northeastLatitude().to<double>()) + ',' +
			fmt(m_metadata.northeastLongitude().to<double>()) + ").",
			__FILE__, __LINE__);
	}

	return meters(elevationFromIndex(latitudeIndex, longitudeIndex));
}

// --------------------------------------------------------------------------------
// 	FUNCTION: decimalDegreeFromDtedDegree (protected )
// --------------------------------------------------------------------------------
degrees<> DTEDTile::decimalDegreeFromDtedDegree(const char ptr[], int length) const
{
	// Extract decimal-degree data from the DTED string: [DDMMSSH, DDDMMSSH, or DDDMMSS.SH]
	// Examples: "374512N", "1223015W", "1223015.3W"
	const std::string search(ptr, ptr + length);
	static const std::regex rx(R"(([0-9]{2,3})([0-9]{2})([0-9]{2})\.?([0-9]?)([NnSsWwEe]))");
	std::smatch m;
	if (!std::regex_search(search, m, rx) || m.size() != 6)
	{
		// If the field is malformed, preserve the old behavior: return NaN degrees.
		return degrees<>(std::numeric_limits<double>::quiet_NaN());
	}

	const double deg = std::stod(m[1].str());
	const double min = std::stod(m[2].str());
	const double sec = std::stod(m[3].str());
	const double tenthsec = m[4].str().empty() ? 0.0 : std::stod(m[4].str());

	double quadrant = 1.0;
	const char hemi = m[5].str().empty() ? 'N' : m[5].str()[0];
	if (hemi == 'S' || hemi == 's' || hemi == 'W' || hemi == 'w')
		quadrant = -1.0;

	return degrees(quadrant * (degrees(deg) + arcminutes(min) + arcseconds(sec) + 0.1 * arcseconds(tenthsec)));
}

// --------------------------------------------------------------------------------
// 	FUNCTION: decimalDegreeFromDtedTenthsec (protected )
// --------------------------------------------------------------------------------
degrees<> DTEDTile::decimalDegreeFromDtedTenthsec(const char ptr[], int length) const
{
	// DTED stores resolution as a 4-character ASCII integer representing 1/10 arc-seconds.
	const std::string search(ptr, ptr + length);
	static const std::regex rx(R"(([0-9]+))");
	std::smatch m;
	if (!std::regex_search(search, m, rx) || m.size() != 2)
		return degrees<>(std::numeric_limits<double>::quiet_NaN());

	const double tenthsec = std::stod(m[1].str());
	return degrees<>(0.1 * arcseconds(tenthsec));
}

// --------------------------------------------------------------------------------
// 	FUNCTION: elevationFromIndex (public )
// --------------------------------------------------------------------------------
int16_t DTEDTile::elevationFromIndex(size_t latIndex, size_t lonIndex) const
{
	// MOST COMMON TYPES FIRST TO HELP THE BRANCH PREDICTOR
	// DTED Level 2 : 0 - 50 degrees North-South
	if (m_metadata.numLatitudeLines() == 3601 && m_metadata.numLongitudeLines() == 3601)
	{
		return elevationFromIndex<DTEDRawFileContents<3601, 3601>>(latIndex, lonIndex);
	}
	// DTED Level 1 : 0 - 50 degrees North-South
	else if (m_metadata.numLatitudeLines() == 1201 && m_metadata.numLongitudeLines() == 1201)
	{
		return elevationFromIndex<DTEDRawFileContents<1201, 1201>>(latIndex, lonIndex);
	}
	// DTED Level 0 : 0 - 50 degrees North-South
	else if (m_metadata.numLatitudeLines() == 121 && m_metadata.numLongitudeLines() == 121)
	{
		return elevationFromIndex<DTEDRawFileContents<121, 121>>(latIndex, lonIndex);
	}
	// LESS COMMON TYPES
	// DTED Level 0 : 50 - 70 degrees North-South
	else if (m_metadata.numLatitudeLines() == 121 && m_metadata.numLongitudeLines() == 61)
	{
		return elevationFromIndex<DTEDRawFileContents<121, 61>>(latIndex, lonIndex);
	}
	// DTED Level 0 : 70 - 75 degrees North-South
	else if (m_metadata.numLatitudeLines() == 121 && m_metadata.numLongitudeLines() == 41)
	{
		return elevationFromIndex<DTEDRawFileContents<121, 41>>(latIndex, lonIndex);
	}
	// DTED Level 0 : 75 - 80 degrees North-South
	else if (m_metadata.numLatitudeLines() == 121 && m_metadata.numLongitudeLines() == 31)
	{
		return elevationFromIndex<DTEDRawFileContents<121, 31>>(latIndex, lonIndex);
	}
	// DTED Level 0 : 80 - 90 degrees North-South
	else if (m_metadata.numLatitudeLines() == 121 && m_metadata.numLongitudeLines() == 21)
	{
		return elevationFromIndex<DTEDRawFileContents<121, 21>>(latIndex, lonIndex);
	}
	// DTED Level 1 : 50 - 70 degrees North-South
	else if (m_metadata.numLatitudeLines() == 1201 && m_metadata.numLongitudeLines() == 601)
	{
		return elevationFromIndex<DTEDRawFileContents<1201, 601>>(latIndex, lonIndex);
	}
	// DTED Level 1 : 70 - 75 degrees North-South
	else if (m_metadata.numLatitudeLines() == 1201 && m_metadata.numLongitudeLines() == 401)
	{
		return elevationFromIndex<DTEDRawFileContents<1201, 401>>(latIndex, lonIndex);
	}
	// DTED Level 1 : 75 - 80 degrees North-South
	else if (m_metadata.numLatitudeLines() == 1201 && m_metadata.numLongitudeLines() == 301)
	{
		return elevationFromIndex<DTEDRawFileContents<1201, 301>>(latIndex, lonIndex);
	}
	// DTED Level 1 : 80 - 90 degrees North-South
	else if (m_metadata.numLatitudeLines() == 1201 && m_metadata.numLongitudeLines() == 201)
	{
		return elevationFromIndex<DTEDRawFileContents<1201, 201>>(latIndex, lonIndex);
	}
	
	// DTED Level 2 : 50 - 70 degrees North-South
	else if (m_metadata.numLatitudeLines() == 3601 && m_metadata.numLongitudeLines() == 1801)
	{
		return elevationFromIndex<DTEDRawFileContents<3601, 1801>>(latIndex, lonIndex);
	}
	// DTED Level 2 : 70 - 75 degrees North-South
	else if (m_metadata.numLatitudeLines() == 3601 && m_metadata.numLongitudeLines() == 1201)
	{
		return elevationFromIndex<DTEDRawFileContents<3601, 1201>>(latIndex, lonIndex);
	}
	// DTED Level 2 : 75 - 80 degrees North-South
	else if (m_metadata.numLatitudeLines() == 3601 && m_metadata.numLongitudeLines() == 901)
	{
		return elevationFromIndex<DTEDRawFileContents<3601, 901>>(latIndex, lonIndex);
	}
	// DTED Level 2 : 80 - 90 degrees North-South
	else if (m_metadata.numLatitudeLines() == 3601 && m_metadata.numLongitudeLines() == 601)
	{
		return elevationFromIndex<DTEDRawFileContents<3601, 601>>(latIndex, lonIndex);
	}
	else
	{
		throw tile_exception(
			"DTED File " + m_filePath.string() +
			" appears to be corrupted. Data record dimensions [" +
			std::to_string(m_metadata.numLatitudeLines()) + "," +
			std::to_string(m_metadata.numLongitudeLines()) +
			"] are invalid.",
			__FILE__, __LINE__);
	}
}
