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
//
// A ground RF site: a short tower stands on a hilltop and sweeps a horizontal beam (0 deg elevation) through
// a full 360 deg azimuth turn. Each azimuth the site emits a level ray (`site.ray(az, 0)`), the ray is marched
// against the selected terrain directory, and the first intersection is a radio line-of-sight / horizon-
// mask point. A yellow ray ends at a terrain hit or runs to the tile edge after a complete search. Grey
// indicates a direction with incomplete coverage. The red hits form the RF horizon footprint. The scan is a full
// 360 deg over a footprint painted before any frame is drawn, so the video loops seamlessly.
//
// Every geometric and rendering step is a library call: `PositionGeodetic::ray` (a look-angle ray from the
// site), `LineOfSight::tryTerrainIntersection` (the geodesic terrain march), and `topography::HillshadeCanvas` (the
// colorized hillshade, the lat/lon->pixel projection, and the ray/dot drawing).
//
//--------------------------------------------------------------------------------------------------

#include <algorithm>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <ranges>
#include <string>
#include <vector>

#include "coordinates.h"
#include "dtedTile.h"
#include "lineOfSight.h"

using namespace coordinates;
using namespace coordinates::topography;
using namespace coordinates::datums;
using namespace units::literals;

using Wgs = WGS84_G1674_MSL;
using Lla = PositionGeodetic<Wgs>;

enum class BeamStatus { Blocked, Clear, Unknown };

struct Beam
{
	Pixel      end;    ///< Terrain hit or a direction clipped to the tile edge
	BeamStatus status;
};

//----------------------------------------------------------------------------------------------------------------------
//	FUNCTION: writePpm [static]
//----------------------------------------------------------------------------------------------------------------------
/// @brief		Write an image to a binary P6 PPM file (the frame-output plumbing, kept out of the demo loop).
/// @param[in]	path	the file to write.
/// @param[in]	image	the image to serialize.
//----------------------------------------------------------------------------------------------------------------------
static void writePpm(const std::filesystem::path& path, const Image& image)
{
	std::ofstream file(path, std::ios::binary);
	file << std::format("P6\n{} {}\n255\n", image.columns(), image.rows());
	file.write(reinterpret_cast<const char*>(image.rgb().data()), static_cast<std::streamsize>(image.rgb().size()));
}

//----------------------------------------------------------------------------------------------------------------------
//	FUNCTION: drawFrame [static]
//----------------------------------------------------------------------------------------------------------------------
/// @brief		Overlay one frame's moving yellow beam (and its red terminus) plus the antenna marker on the footprint.
/// @details	The footprint base already carries the full red horizon mask, so only the yellow ray differs per frame
///				-- the per-frame overlay plumbing, kept out of the demo loop.
/// @param[in]	footprint		the base image (the finished red footprint + antenna) every frame draws over.
/// @param[in]	antennaPixel	the tower antenna's pixel on the canvas.
/// @param[in]	beam			the resolved azimuth this frame paints.
/// @return		the frame image with the swept beam overlaid.
//----------------------------------------------------------------------------------------------------------------------
static Image drawFrame(const Image& footprint, Pixel antennaPixel, const Beam& beam)
{
	Image frame = footprint;
	frame.line(antennaPixel, beam.end, beam.status == BeamStatus::Unknown ? Color{160, 160, 160} : Color{255, 240, 0});
	if (beam.status == BeamStatus::Blocked)
		frame.disc(beam.end, 1, Color{255, 40, 40});
	frame.disc(antennaPixel, 5, Color{255, 255, 255});         // antenna, white (over any ray pixels)
	frame.disc(antennaPixel, 2, Color{0, 0, 0});
	return frame;
}

//----------------------------------------------------------------------------------------------------------------------
//	FUNCTION: main
//----------------------------------------------------------------------------------------------------------------------
/// @brief		Sweep a level 0-deg beam through a full 360 deg turn, march each beam to the terrain, and render the
///				moving yellow ray over the accumulating red terrain-hit (RF horizon) footprint on the hillshade.
//----------------------------------------------------------------------------------------------------------------------
int main(const int argc, char** argv)
{
	const std::filesystem::path tilePath = (argc > 1) ? argv[1] : "test/resources/w115_n37.dt2";
	const std::filesystem::path outPath  = (argc > 2) ? argv[2] : "towerHorizonScan.ppm";
	const std::filesystem::path frameDir = (argc > 3) ? argv[3] : "";

	DTEDTile tile(tilePath.string());
	tile.load();

	HillshadeCanvas canvas(&tile, 9.0_arcsec);

	// The tower: a 10 ft mast on a hilltop. tile.elevation() is a typed length (meters); adding a feet mast
	// just works -- units converts feet<->meters and the sum is the antenna's MSL altitude, no manual math.
	const units::angle::degrees<> siteLat{37.66389}, siteLon{-114.85825};
	const units::length::feet<>   towerHeight{10.0};
	const auto                    floorElev = tile.elevation(siteLat, siteLon);
	const Lla                     antenna(siteLat, siteLon, floorElev + towerHeight);
	const Pixel                   antennaPixel = canvas.project(siteLat, siteLon);
	const Terrain                 terrain{DTEDTiles{std::filesystem::absolute(tilePath).parent_path()}};
	const LineOfSight             los(antenna, terrain, LineOfSightOptions{});

	std::cout << "=== Tower RF horizon scan ===\n"
	          << std::format("Tower: {:.4f}, {:.4f}  floor {:.0f} m + {:.0f} ft antenna\n", siteLat.value(), siteLon.value(), floorElev.value(), towerHeight.value())
	          << "Beam: 0 deg elevation (level), azimuth sweeping a full 360 deg turn, 0 roll.\n";

	// One full turn -- the last frame's ray meets the first frame's, so the video loops seamlessly.
	const auto azimuths = std::views::iota(0, 360);

	// Resolve each azimuth once. A ray that runs beyond the available data has an unknown horizon.
	const auto resolve = [&](int azimuth) -> Beam
	{
		const auto beam   = ray(antenna, units::angle::degrees<>(azimuth), 0.0_deg);
		const auto result = los.tryTerrainIntersection(beam);
		if (result && *result)
			return {canvas.project((*result)->hit), BeamStatus::Blocked};
		if (!result && result.error() != TerrainError::OutsideCoverage && result.error() != TerrainError::NoData && result.error() != TerrainError::Ocean)
			throw TerrainException(result.error());
		return {canvas.project(Lla(beam.pointAt(300000.0_m))), result ? BeamStatus::Clear : BeamStatus::Unknown};
	};
	std::vector<Beam> beams;
	beams.reserve(360);
	for (const int azimuth : azimuths)
		beams.push_back(resolve(azimuth));

	// The base every frame draws over: the finished red footprint + the white antenna marker.
	Image footprint = canvas.blank();
	for (const Beam& beam : beams)
		if (beam.status == BeamStatus::Blocked)
			footprint.plot(beam.end, Color{255, 40, 40});
	footprint.disc(antennaPixel, 5, Color{255, 255, 255});
	footprint.disc(antennaPixel, 2, Color{0, 0, 0});

	if (!frameDir.empty())
		for (const int frame : std::views::iota(0, static_cast<int>(beams.size())))
			writePpm(frameDir / std::format("frame_{:04}.ppm", frame), drawFrame(footprint, antennaPixel, beams[static_cast<std::size_t>(frame)]));

	writePpm(outPath, footprint);

	const auto hits    = std::ranges::count(beams, BeamStatus::Blocked, &Beam::status);
	const auto unknown = std::ranges::count(beams, BeamStatus::Unknown, &Beam::status);
	std::cout << std::format("Beam hits: {}   clear within range: {}   incomplete coverage: {}\n", hits, std::ssize(beams) - hits - unknown, unknown)
	          << "White = antenna, yellow = swept beam, grey = unknown horizon, red = terrain hits.\n"
	          << std::format("Still: {}{}\n", outPath.string(), frameDir.empty() ? "" : "   (frames in the given dir)");
	return 0;
}
