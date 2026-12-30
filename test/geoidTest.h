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

#ifndef geoidTest_h__
#define geoidTest_h__

//------------------------
//	INCLUDES
//------------------------

#include <geoid.h>
#include <stdexcept>
#include <string_view>
#include <type_traits>

using namespace coordinates;
using namespace units;
using namespace units::length;
using namespace units::angle;
using namespace units::time;

// The fixture for testing
class GeoidTest : public ::testing::Test
{
protected:
    // You can remove any or all of the following functions if its body
    // is empty.

    GeoidTest()
    {
        // You can do set-up work for each test here.
    }

    virtual ~GeoidTest()
    {
        // You can do clean-up work that doesn't throw exceptions here.
    }

    // If the constructor and destructor are not enough for setting up
    // and cleaning up each test, you can define the following methods:

    virtual void SetUp()
    {
        // Code here will be called immediately after the constructor (right
        // before each test).
    }

    virtual void TearDown()
    {
        // Code here will be called immediately after each test (right
        // before the destructor).
    }

    // Objects declared here can be used by all tests in the test case for Foo.
};

// TEST THE IS_GEOID CONCEPT CHECKER
TEST_F(GeoidTest, is_geoid)
{
    EXPECT_TRUE(coordinates::traits::is_geoid<geoids::EGM96>);
    EXPECT_TRUE(coordinates::traits::is_geoid<geoids::NULL_GEOID>);
    EXPECT_TRUE(coordinates::traits::is_geoid<geoids::GEOID12A>);
    EXPECT_FALSE(coordinates::traits::is_geoid<ellipsoids::WGS84>);
}

TEST_F(GeoidTest, EGM96)
{
    // Test the dimensions, and (near the) 4 corners of the lookup table to make sure we haven't screwed it up.
    // We don't test the actual corners because the NGA's online calculator can't do it :P
    // God help us if someone accidentally edits the LUT in the middle.

    // truth values are from http://earth-info.nga.mil/GandG/wgs84/gravitymod/egm96/intpt.html and
    // http://earth-info.nga.mil/GandG/wgs84/gravitymod/egm96/outintpt.dat

    auto test1 = geoids::EGM96::undulation(38.628155_deg, 269.779155_deg);
    auto test2 = geoids::EGM96::undulation(-14.621217_deg, 305.021114_deg);
    auto test3 = geoids::EGM96::undulation(46.874319_deg, 102.448729_deg);
    auto test4 = geoids::EGM96::undulation(-23.617446_deg, 133.874712_deg);
    auto test5 = geoids::EGM96::undulation(38.625473_deg, 359.999500_deg);
    auto test6 = geoids::EGM96::undulation(-00.466744_deg, 0.002300_deg);
    auto boston = geoids::EGM96::undulation(42.3550_deg, -71.0656_deg);
    auto nevada = geoids::EGM96::undulation(37.2350_deg, -115.8111_deg);
    auto exact = geoids::EGM96::undulation(25.75_deg, 121.25_deg);

    // test accuracy to ~1cm
    EXPECT_UNITS_NEAR(-31.628_m, test1, 1.1_cm);
    EXPECT_UNITS_NEAR(-2.969_m, test2, 1.1_cm);
    EXPECT_UNITS_NEAR(-43.575_m, test3, 1.1_cm);
    EXPECT_UNITS_NEAR(15.871_m, test4, 1.1_cm);
    EXPECT_UNITS_NEAR(50.066_m, test5, 1.1_cm);
    EXPECT_UNITS_NEAR(17.329_m, test6, 1.1_cm);
    EXPECT_UNITS_NEAR(-28.550_m, boston, 1.1_cm);
    EXPECT_UNITS_NEAR(-26.449_m, nevada, 1.1_cm);
    EXPECT_UNITS_NEAR(17.502_m, exact, 1.1_cm);
}

TEST_F(GeoidTest, GEOID12A)
{
    // Truth values are from: http://www.ngs.noaa.gov/cgi-bin/GEOID_STUFF/geoid12A_prompt1.prl

    // out of bounds of the geoid LUT
    EXPECT_THROW(geoids::GEOID12A::undulation(23_deg, -130_deg), std::runtime_error);
    EXPECT_THROW(geoids::GEOID12A::undulation(23_deg, -60_deg), std::runtime_error);
    EXPECT_THROW(geoids::GEOID12A::undulation(24_deg, -131_deg), std::runtime_error);
    EXPECT_THROW(geoids::GEOID12A::undulation(24_deg, -59_deg), std::runtime_error);
    EXPECT_THROW(geoids::GEOID12A::undulation(59_deg, -130_deg), std::runtime_error);
    EXPECT_THROW(geoids::GEOID12A::undulation(59_deg, -60_deg), std::runtime_error);
    EXPECT_THROW(geoids::GEOID12A::undulation(58_deg, -131_deg), std::runtime_error);
    EXPECT_THROW(geoids::GEOID12A::undulation(58_deg, -59_deg), std::runtime_error);

    auto Miami = geoids::GEOID12A::undulation(25.7617_deg, -80.1918_deg);
    auto DC = geoids::GEOID12A::undulation(38.9072_deg, -77.0369_deg);
    auto Boston = geoids::GEOID12A::undulation(42.3601_deg, -71.0589_deg);
    auto Chicago = geoids::GEOID12A::undulation(41.8781_deg, -87.6298_deg);
    auto ElPaso = geoids::GEOID12A::undulation(31.7619_deg, -106.4850_deg);
    auto Boise = geoids::GEOID12A::undulation(43.6187_deg, -116.2146_deg);
    auto LosAngeles = geoids::GEOID12A::undulation(34.0522_deg, -118.2437_deg);
    auto SanFrancisco = geoids::GEOID12A::undulation(37.7749_deg, -122.4194_deg);
    auto Portland = geoids::GEOID12A::undulation(45.5231_deg, -122.6765_deg);

    EXPECT_UNITS_NEAR(-25.527_m, Miami, 1_mm); // Miami
    EXPECT_UNITS_NEAR(-32.052_m, DC, 1_mm); // D.C
    EXPECT_UNITS_NEAR(-27.734_m, Boston, 1_mm); // Boston
    EXPECT_UNITS_NEAR(-33.583_m, Chicago, 1_mm); // Chicago
    EXPECT_UNITS_NEAR(-24.073_m, ElPaso, 1_mm); // El Paso
    EXPECT_UNITS_NEAR(-16.815_m, Boise, 1_mm); // Boise
    EXPECT_UNITS_NEAR(-35.105_m, LosAngeles, 1_mm);// Los Angeles
    EXPECT_UNITS_NEAR(-32.518_m, SanFrancisco, 1_mm);// San Francisco
    EXPECT_UNITS_NEAR(-22.832_m, Portland, 1_mm); // Portland
}

TEST_F(GeoidTest, usggOutOfBoundsIdentifiesModel)
{
    const auto check = [](degrees<> lat, degrees<> lon)
    {
        try
        {
            geoids::USGG2012::undulation(lat, lon);
            FAIL() << "Expected a USGG2012 coverage error";
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_TRUE(std::string_view(error.what()).contains("USGG2012"));
        }
    };
    check(23_deg, -90_deg);
    check(42_deg, -59_deg);
}

TEST_F(GeoidTest, USGG2012)
{
    // Truth values are from: http://www.ngs.noaa.gov/cgi-bin/GEOID_STUFF/usgg2012_prompt1.prl

    // out of bounds of the geoid LUT
    EXPECT_THROW(geoids::USGG2012::undulation(23_deg, -130_deg), std::runtime_error);
    EXPECT_THROW(geoids::USGG2012::undulation(23_deg, -60_deg), std::runtime_error);
    EXPECT_THROW(geoids::USGG2012::undulation(24_deg, -131_deg), std::runtime_error);
    EXPECT_THROW(geoids::USGG2012::undulation(24_deg, -59_deg), std::runtime_error);
    EXPECT_THROW(geoids::USGG2012::undulation(59_deg, -130_deg), std::runtime_error);
    EXPECT_THROW(geoids::USGG2012::undulation(59_deg, -60_deg), std::runtime_error);
    EXPECT_THROW(geoids::USGG2012::undulation(58_deg, -131_deg), std::runtime_error);
    EXPECT_THROW(geoids::USGG2012::undulation(58_deg, -59_deg), std::runtime_error);

    auto Miami = geoids::USGG2012::undulation(25.7617_deg, -80.1918_deg);
    auto DC = geoids::USGG2012::undulation(38.9072_deg, -77.0369_deg);
    auto Boston = geoids::USGG2012::undulation(42.3601_deg, -71.0589_deg);
    auto Chicago = geoids::USGG2012::undulation(41.8781_deg, -87.6298_deg);
    auto ElPaso = geoids::USGG2012::undulation(31.7619_deg, -106.4850_deg);
    auto Boise = geoids::USGG2012::undulation(43.6187_deg, -116.2146_deg);
    auto LosAngeles = geoids::USGG2012::undulation(34.0522_deg, -118.2437_deg);
    auto SanFrancisco = geoids::USGG2012::undulation(37.7749_deg, -122.4194_deg);
    auto Portland = geoids::USGG2012::undulation(45.5231_deg, -122.6765_deg);

    EXPECT_UNITS_NEAR(-27.169_m, Miami, 1_mm); // Miami
    EXPECT_UNITS_NEAR(-32.932_m, DC, 1_mm); // D.C
    EXPECT_UNITS_NEAR(-28.595_m, Boston, 1_mm); // Boston
    EXPECT_UNITS_NEAR(-33.912_m, Chicago, 1_mm); // Chicago
    EXPECT_UNITS_NEAR(-24.805_m, ElPaso, 1_mm); // El Paso
    EXPECT_UNITS_NEAR(-16.434_m, Boise, 1_mm); // Boise
    EXPECT_UNITS_NEAR(-35.202_m, LosAngeles, 1_mm);// Los Angeles
    EXPECT_UNITS_NEAR(-32.208_m, SanFrancisco, 1_mm);// San Francisco
    EXPECT_UNITS_NEAR(-22.073_m, Portland, 1_mm); // Portland
}

#endif // geoidTest_h__