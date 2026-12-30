// SPDX-License-Identifier: MIT
#if defined(COORDINATES_ENABLE_GEOGRAPHY) && COORDINATES_ENABLE_GEOGRAPHY

#	include "geography.h"
#	include <fstream>
#	include <gtest/gtest.h>

namespace
{
	using namespace units::angle;
	using namespace units::length;

	class Geography : public ::testing::Test
	{
	protected:
		std::filesystem::path file;
		void                  SetUp() override
		{
			file = std::string("geometry-") + ::testing::UnitTest::GetInstance()->current_test_info()->name() + ".tmp";
			ASSERT_FALSE(std::filesystem::exists(file));
		}
		void write(std::string_view data) const
		{
			std::ofstream output(file);
			output.exceptions(std::ios::badbit | std::ios::failbit);
			output << data;
			output.close();
		}
		void TearDown() override
		{
			if (!HasFatalFailure())
				std::filesystem::remove(file);
		}
	};

	TEST_F(Geography, selectsCountryAndRetainsMultipartHoles)
	{
		write(R"({"type":"FeatureCollection","features":[
        {"type":"Feature","properties":{"ADMIN":"Other"},"geometry":{"type":"Point","coordinates":[1,2]}},
        {"type":"Feature","properties":{"ADMIN":"Australia"},"geometry":{"type":"MultiPolygon","coordinates":[
            [[[120,-20],[130,-20],[130,-10],[120,-20]],[[125,-19],[126,-18],[126,-19],[125,-19]]],
            [[[145,-40],[145,-41],[146,-41],[145,-40]]]]}}]})");
		const GeoJSON australia(file, "ADMIN", "Australia");
		EXPECT_THROW((void) GeoJSON(file, "ADMIN", "Missing"), std::runtime_error);
		const auto& paths = australia.paths();
		ASSERT_EQ(paths.size(), 3u);
		EXPECT_EQ(paths[0].name, "Australia");
		EXPECT_EQ(paths[0].feature, 1u);
		EXPECT_TRUE(paths[0].closed);
		EXPECT_FALSE(paths[0].hole);
		EXPECT_TRUE(paths[1].hole);
		EXPECT_FALSE(paths[2].hole);
		EXPECT_EQ(paths[2].feature, paths[0].feature);
		EXPECT_DOUBLE_EQ(paths[2].points.front().latitude().to<degrees<>>().to<double>(), -40);
		EXPECT_DOUBLE_EQ(paths[2].points.front().longitude().to<degrees<>>().to<double>(), 145);
	}

	TEST_F(Geography, readsMixedGeometryAndEllipsoidHeights)
	{
		write(R"({"type":"GeometryCollection","geometries":[
        {"type":"MultiLineString","coordinates":[[[1,2],[3,4]],[[5,6],[7,8]]]},
        {"type":"MultiPoint","coordinates":[[1,2,10],[4,5]]}]})");
		const GeoJSON data(file);
		ASSERT_EQ(data.paths().size(), 4u);
		EXPECT_DOUBLE_EQ(data.paths()[2].points.front().altitude().to<meters<>>().to<double>(), 10);
		EXPECT_FALSE(data.paths()[3].altitudes.front().has_value());
	}

	TEST_F(Geography, readsPrefixedKmlGeometryWithoutAssumingHeightReference)
	{
		write(R"(<k:kml xmlns:k="http://www.opengis.net/kml/2.2"><k:Folder><k:Placemark>
        <k:name>A &amp; B</k:name><k:MultiGeometry>
        <k:Point><k:coordinates>123,-42,43</k:coordinates></k:Point>
        <k:LineString><k:altitudeMode>absolute</k:altitudeMode><k:coordinates>1,2,3 4,5,6</k:coordinates></k:LineString>
        <k:Polygon><k:outerBoundaryIs><k:LinearRing><k:coordinates>1,1 8,1 8,8 1,1</k:coordinates></k:LinearRing></k:outerBoundaryIs>
        <k:innerBoundaryIs><k:LinearRing><k:coordinates>3,2 5,2 5,3 3,2</k:coordinates></k:LinearRing></k:innerBoundaryIs></k:Polygon>
        </k:MultiGeometry></k:Placemark></k:Folder></k:kml>)");
		const KML data(file);
		ASSERT_EQ(data.paths().size(), 4u);
		EXPECT_TRUE(data.paths()[3].hole);
		EXPECT_EQ(data.paths()[0].name, "A & B");
		EXPECT_EQ(data.paths()[1].altitudeMode, "absolute");
		EXPECT_DOUBLE_EQ(data.paths()[1].altitudes.front().value().to<double>(), 3);
		EXPECT_DOUBLE_EQ(data.paths()[1].points.front().altitude().to<meters<>>().to<double>(), 0);
	}

	TEST_F(Geography, keepsTrackSegmentsSeparate)
	{
		write(R"(<gpx><wpt lat="1" lon="2"/><rte><rtept lat="3" lon="4"/></rte><trk>
        <trkseg><trkpt lat="5" lon="6"><ele>42</ele></trkpt></trkseg>
        <trkseg><trkpt lat="7" lon="8"/></trkseg></trk></gpx>)");
		const GPX data(file);
		ASSERT_EQ(data.paths().size(), 4u);
		EXPECT_EQ(data.paths()[2].feature, data.paths()[3].feature);
		EXPECT_DOUBLE_EQ(data.paths()[2].altitudes.front().value().to<double>(), 42);
	}

	TEST_F(Geography, rejectsMalformedOrUnsupportedInputs)
	{
		EXPECT_THROW((void) GeoJSON(file), std::runtime_error);
		write(R"({"type":"Point","coordinates":[1,92]})");
		EXPECT_THROW((void) GeoJSON(file), std::runtime_error);
		write(R"({"type":"Polygon","coordinates":[[[1,1],[2,2],[3,3],[4,4]]]})");
		EXPECT_THROW((void) GeoJSON(file), std::runtime_error);
		write(R"({"type":"Point","crs":{"type":"name","properties":{"name":"EPSG:3857"}},"coordinates":[1,2]})");
		EXPECT_THROW((void) GeoJSON(file), std::runtime_error);
		write("<kml><NetworkLink/></kml>");
		EXPECT_THROW((void) KML(file), std::runtime_error);
		write("<!DOCTYPE kml><kml/>");
		EXPECT_THROW((void) KML(file), std::runtime_error);
		write("<kml><Placemark><Point><coordinates>0,nan</coordinates></Point></Placemark></kml>");
		EXPECT_THROW((void) KML(file), std::runtime_error);
		write("<gpx><wpt lat='2'/></gpx>");
		EXPECT_THROW((void) GPX(file), std::runtime_error);
	}
}    // namespace

#endif
