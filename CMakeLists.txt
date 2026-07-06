cmake_minimum_required(VERSION 3.16)
project(thermo_fasttrigger CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(otcsdk REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs videoio)
find_package(yaml-cpp REQUIRED)
find_package(Threads REQUIRED)

find_library(M3API_LIBRARY m3api REQUIRED)
find_path(M3API_INCLUDE_DIR m3api/xiApi.h)

add_executable(thermo_fasttrigger
  src/main.cpp
  src/config.cpp
  src/thermal_camera.cpp
  src/ximea_camera.cpp
  src/recorder.cpp
  src/webserver.cpp
)

target_include_directories(thermo_fasttrigger PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party
  ${M3API_INCLUDE_DIR}
)

target_link_libraries(thermo_fasttrigger PRIVATE
  otcsdk::otcsdk
  ${M3API_LIBRARY}
  ${OpenCV_LIBS}
  yaml-cpp::yaml-cpp
  Threads::Threads
)
