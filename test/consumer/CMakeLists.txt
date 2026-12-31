cmake_minimum_required(VERSION 3.28)
project(coordinates_consumer LANGUAGES CXX)

if(COORDINATES_TEST_SUBPROJECT)
    add_subdirectory(../.. coordinates)
else()
    find_package(coordinates 2.0.0 EXACT CONFIG REQUIRED)
endif()

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE coordinates::coordinates)
