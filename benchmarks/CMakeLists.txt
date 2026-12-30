cmake_minimum_required(VERSION 3.25)
project(terrain_benchmark LANGUAGES CXX)

find_package(coordinates CONFIG REQUIRED)
add_executable(terrain terrain.cpp)
target_link_libraries(terrain PRIVATE coordinates::coordinates)
