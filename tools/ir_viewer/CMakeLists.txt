cmake_minimum_required(VERSION 3.16)

project(ir_viewer VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (Release, Debug, etc.)" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(otcsdk REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core highgui imgproc)

add_executable(ir_viewer main.cpp)

target_link_libraries(ir_viewer PRIVATE otcsdk::otcsdk ${OpenCV_LIBS})
target_include_directories(ir_viewer PRIVATE ${OpenCV_INCLUDE_DIRS})
