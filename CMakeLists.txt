cmake_minimum_required(VERSION 3.24)
project(MYGIS VERSION 2.0.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
option(MYGIS_TESTS "Build regression tests" ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Svg Concurrent PrintSupport)
find_path(GDAL_INCLUDE_DIR gdal_priv.h PATH_SUFFIXES gdal REQUIRED)
find_library(GDAL_LIB NAMES gdal gdal_i REQUIRED)
find_library(PROJ_LIB NAMES proj REQUIRED)
find_library(GEOS_LIB NAMES geos_c REQUIRED)
find_path(PROJ_INCLUDE_DIR geodesic.h REQUIRED)
if(MSVC)
  # CMake 3.28 can misdecode the compiler's Chinese /showIncludes marker in a UTF-8 terminal.
  if(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX MATCHES "^娉")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "注意: 包含文件: ")
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "${CMAKE_CL_SHOWINCLUDES_PREFIX}")
  endif()
  add_compile_options(/utf-8 /bigobj /permissive- /W4 /wd4100 /wd4127 /Zc:__cplusplus)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()
add_library(mygis_core STATIC
  src/core/context.cpp
  src/analysis/bridge.cpp
  src/analysis/raster_jobs.cpp
  src/analysis/formula.cpp
  src/analysis/raster.cpp
  src/core/spatial_index.cpp
  src/analysis/vector.cpp
  src/core/output.cpp
  src/core/vector_io.cpp
  src/core/geo.cpp
)
target_include_directories(mygis_core PUBLIC src)
target_include_directories(mygis_core SYSTEM PUBLIC "${GDAL_INCLUDE_DIR}" "${PROJ_INCLUDE_DIR}")
target_link_libraries(mygis_core PUBLIC Qt6::Core Qt6::Gui ${GDAL_LIB} ${PROJ_LIB} ${GEOS_LIB})

if(MYGIS_TESTS)
  enable_testing()
  find_package(Qt6 REQUIRED COMPONENTS Test)
  function(add_gis_test name)
    add_executable(${name} tests/${name}.cpp)
    target_link_libraries(${name} PRIVATE mygis_core Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
  endfunction()
  add_gis_test(runtime_tests)
  add_gis_test(raster_jobs_tests)
  add_gis_test(raster_tests)
  add_gis_test(vector_tests)
  add_gis_test(io_tests)
endif()

