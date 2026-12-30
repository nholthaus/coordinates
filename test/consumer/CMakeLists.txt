cmake_minimum_required(VERSION 3.28)
project(coordinates_consumer LANGUAGES CXX)

find_package(coordinates 2.0.0 EXACT CONFIG REQUIRED)

add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE coordinates::coordinates)
