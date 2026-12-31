# ----------------------------
# Examples
# ----------------------------
# Each example is a single C++23 source file linked to the library.
function(coordinates_add_example name)
	add_executable(${name} ${name}.cpp)
	target_compile_features(${name} PRIVATE cxx_std_23)
	set_target_properties(${name} PROPERTIES CXX_EXTENSIONS OFF)
	target_link_libraries(${name} PRIVATE coordinates::coordinates)
	coordinates_set_warnings(${name})
endfunction()

coordinates_add_example(stationMotion)
if (COORDINATES_BUILD_TESTS)
	add_test(NAME examples.stationMotion COMMAND stationMotion)
endif()

if (NOT COORDINATES_ENABLE_DTED)
	message(STATUS "coordinates: skipping DTED examples")
	return()
endif()

# Stage the existing examples' runtime tile beside each executable.
set(_example_tile "${PROJECT_SOURCE_DIR}/test/resources/w115_n37.dt2")
foreach(name IN ITEMS sensorTerrainHit towerHorizonScan f35Attitude)
	coordinates_add_example(${name})
	if (EXISTS "${_example_tile}")
		add_custom_command(TARGET ${name} POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${name}>/test/resources"
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
				"${_example_tile}"
				"$<TARGET_FILE_DIR:${name}>/test/resources/w115_n37.dt2"
				VERBATIM)
	endif()
endforeach()
