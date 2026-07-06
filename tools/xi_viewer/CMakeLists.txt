cmake_minimum_required(VERSION 3.16)

project(xi_viewer VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (Release, Debug, etc.)" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenCV REQUIRED COMPONENTS core highgui imgproc)
find_library(M3API_LIBRARY m3api REQUIRED HINTS /usr/lib /opt/XIMEA/lib)
find_path(M3API_INCLUDE_DIR m3api/xiApi.h HINTS /usr/include /opt/XIMEA/include REQUIRED)

add_executable(xi_viewer main.cpp)

target_link_libraries(xi_viewer PRIVATE ${M3API_LIBRARY} ${OpenCV_LIBS})
target_include_directories(xi_viewer PRIVATE ${M3API_INCLUDE_DIR} ${OpenCV_INCLUDE_DIRS})
