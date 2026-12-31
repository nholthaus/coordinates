include(FetchContent)

FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.15.2
)

if (MSVC)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
endif()

FetchContent_MakeAvailable(googletest)

# Each test suite is its own translation unit under suites/, so they compile in parallel and
# rebuild incrementally. main.cpp provides the GoogleTest entry point; the suites register their
# tests via static initialization. (Line-of-sight suites are intentionally excluded until LOS is
# enabled.)
file(GLOB _test_suite_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/suites/*.cpp")

add_executable(coordTest
        main.cpp
        ${_test_suite_sources}
)

target_compile_features(coordTest PRIVATE cxx_std_23)
set_target_properties(coordTest PROPERTIES
        CXX_EXTENSIONS OFF
        RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin/unitTests"
)

target_link_libraries(coordTest PRIVATE
        GTest::gtest
        coordinates::coordinates
)

coordinates_set_warnings(coordTest)

# A local copy of the ICGEM degree-360 file enables the independent full-field comparisons.
set(COORDINATES_TEST_EGM96_FILE "" CACHE FILEPATH "Optional EGM96.gfc file for gravity tests")
if (COORDINATES_TEST_EGM96_FILE)
    if (NOT EXISTS "${COORDINATES_TEST_EGM96_FILE}")
        message(FATAL_ERROR "COORDINATES_TEST_EGM96_FILE must point to EGM96.gfc")
    endif()
    set_source_files_properties(suites/egm96gravitytest.cpp PROPERTIES
        COMPILE_DEFINITIONS "COORDINATES_TEST_EGM96_FILE=\"${COORDINATES_TEST_EGM96_FILE}\"")
endif()

if (COORDINATES_ENABLE_GEOTIFF)
    set(COORDINATES_TEST_EGM2008_FILE "" CACHE FILEPATH "Optional local PROJ us_nga_egm08_25.tif")
    if (COORDINATES_TEST_EGM2008_FILE)
        if (NOT EXISTS "${COORDINATES_TEST_EGM2008_FILE}")
            message(FATAL_ERROR "COORDINATES_TEST_EGM2008_FILE must point to us_nga_egm08_25.tif")
        endif()
        set_source_files_properties(suites/egm2008test.cpp PROPERTIES
            COMPILE_DEFINITIONS "COORDINATES_TEST_EGM2008_FILE=\"${COORDINATES_TEST_EGM2008_FILE}\"")
    endif()
    # Write small deterministic fixtures through the same installed GDAL package.
    target_link_libraries(coordTest PRIVATE GDAL::GDAL)
    set(COORDINATES_TEST_COPERNICUS_DIR "" CACHE PATH "Optional GLO-90 N71 E179 and W180 tiles for the antimeridian test")
    if (COORDINATES_TEST_COPERNICUS_DIR)
        set_property(SOURCE suites/geotiffterraintest.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            "COORDINATES_TEST_COPERNICUS_DIR=\"${COORDINATES_TEST_COPERNICUS_DIR}\"")
    endif()

    set(COORDINATES_TEST_3DEP_FILE "" CACHE FILEPATH "Optional USGS n42w070 one arc-second DEM from 2023-01-17")
    if (COORDINATES_TEST_3DEP_FILE)
        file(SHA256 "${COORDINATES_TEST_3DEP_FILE}" _3dep_hash)
        if (NOT _3dep_hash STREQUAL "db52691b722394b1f473d34c6dd47961cf7a9ddffc8e411e4952b72a6189f203")
            message(FATAL_ERROR "The Cape Cod reference values require the n42w070 tile documented in docs/geotiff.md")
        endif()
        set_property(SOURCE suites/geotiffterraintest.cpp APPEND PROPERTY COMPILE_DEFINITIONS
            "COORDINATES_TEST_3DEP_FILE=\"${COORDINATES_TEST_3DEP_FILE}\"")
    endif()
endif()

target_include_directories(coordTest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

# resources copy
set(_test_resource_src_dir "${CMAKE_CURRENT_SOURCE_DIR}/resources")
set(_test_resource_dst_dir "$<TARGET_FILE_DIR:coordTest>/resources")

add_custom_command(TARGET coordTest POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${_test_resource_src_dir}"
        "${_test_resource_dst_dir}"
        VERBATIM
)

include(GoogleTest)
# Allow a cold Debug executable time to list tests on a busy runner.
gtest_discover_tests(coordTest
        DISCOVERY_TIMEOUT 30
        WORKING_DIRECTORY "$<TARGET_FILE_DIR:coordTest>"
)
