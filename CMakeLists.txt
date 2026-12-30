cmake_minimum_required(VERSION 3.24)
project(MYGIS VERSION 2.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
option(MYGIS_TESTS "Build regression tests" ON)
find_package(Qt6 6.10 REQUIRED COMPONENTS Core Gui Widgets Svg Concurrent PrintSupport)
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
  src/core/maps.cpp
  src/map/legend.cpp
  src/map/relief.cpp
  src/analysis/service.cpp
  src/analysis/network.cpp
  src/analysis/selection.cpp
  src/core/vector_export.cpp
  src/analysis/profile.cpp
  src/analysis/surface.cpp
  src/analysis/terrain.cpp
  src/analysis/grid_warp.cpp
  src/core/navigation.cpp
  src/core/validation.cpp
  src/analysis/polygonize.cpp
  src/analysis/merge.cpp
  src/map/snap.cpp
  src/analysis/registration.cpp
  src/analysis/verify.cpp
  src/analysis/quality.cpp
  src/analysis/spectral.cpp
  src/analysis/attributes.cpp
  src/core/table.cpp
  src/core/portable.cpp
  src/core/sources.cpp
  src/core/references.cpp
  src/analysis/route.cpp
  src/analysis/raster_convert.cpp
  src/map/layout.cpp
  src/map/layout_check.cpp
  src/map/layout_settings.cpp
  src/map/layout_template.cpp
  src/map/series.cpp
  src/analysis/batch.cpp
  src/analysis/classify.cpp
  src/core/edit.cpp
  src/analysis/operation.cpp
  src/core/demo.cpp
  src/map/renderer.cpp
  src/map/symbols.cpp
  src/map/cartography.cpp
  src/map/lettering.cpp
  src/map/label_edit.cpp
  src/core/project.cpp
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
target_link_libraries(mygis_core PUBLIC Qt6::Core Qt6::Gui Qt6::Svg ${GDAL_LIB} ${PROJ_LIB} ${GEOS_LIB})

add_library(mygis_ui STATIC
  src/ui/widgets.cpp
  src/ui/selection_dialog.cpp
  src/ui/vector_export.cpp
  src/ui/profile.cpp
  src/ui/window_navigation.cpp
  src/ui/comparison.cpp
  src/ui/canvas_edit.cpp
  src/ui/registration.cpp
  src/ui/window_attributes.cpp
  src/ui/table_import.cpp
  src/ui/references.cpp
  src/ui/window_route.cpp
  src/ui/guide.cpp
  src/ui/layout_dialog.cpp
  src/ui/layout_check_dialog.cpp
  src/ui/template_dialog.cpp
  src/ui/label_dialog.cpp
  src/ui/book_dialog.cpp
  src/ui/area_dialog.cpp
  src/ui/layout_canvas.cpp
  src/ui/relief_dialog.cpp
  src/ui/batch.cpp
  src/ui/details.cpp
  src/ui/style.cpp
  src/ui/map_preview.cpp
  src/ui/palette_dialog.cpp
  src/ui/window_process.cpp
  src/ui/window_edit.cpp
  src/ui/window_io.cpp
  src/ui/attributes.cpp
  src/ui/window.cpp
  src/ui/window_maps.cpp
  src/ui/attributes.h
  src/ui/tool_dialog.cpp
  src/ui/catalog.cpp
  src/ui/tool_finder.cpp
  src/ui/toolbox.cpp
  src/ui/task_cards.cpp
  src/ui/task_data.cpp
  src/ui/layers.cpp
  src/ui/layer_key.cpp
  src/ui/jobs.cpp
  src/ui/canvas.cpp
)
target_link_libraries(mygis_ui PUBLIC mygis_core Qt6::Widgets Qt6::Svg Qt6::Concurrent Qt6::PrintSupport)

add_executable(mygis_icon EXCLUDE_FROM_ALL scripts/icon.cpp)
target_link_libraries(mygis_icon PRIVATE Qt6::Svg)

add_executable(MYGIS WIN32 src/main.cpp src/self_test.cpp assets/ui.qrc)
target_link_libraries(MYGIS PRIVATE mygis_ui)
target_compile_definitions(MYGIS PRIVATE MYGIS_VERSION="${PROJECT_VERSION}")

if(WIN32)
  enable_language(RC)
  configure_file(assets/windows.rc.in "${CMAKE_CURRENT_BINARY_DIR}/windows.rc" @ONLY)
  target_sources(MYGIS PRIVATE assets/mygis.manifest "${CMAKE_CURRENT_BINARY_DIR}/windows.rc")
  add_executable(mygis_launcher WIN32 src/windows/launch.cpp "${CMAKE_CURRENT_BINARY_DIR}/windows.rc")
  target_link_libraries(mygis_launcher PRIVATE shell32)
  set_target_properties(mygis_launcher PROPERTIES AUTOMOC OFF AUTORCC OFF MSVC_RUNTIME_LIBRARY MultiThreaded)
  add_dependencies(MYGIS mygis_launcher)
endif()

if(MYGIS_TESTS)
  enable_testing()
  find_package(Qt6 REQUIRED COMPONENTS Test)
  function(add_gis_test name)
    add_executable(${name} tests/${name}.cpp)
    if(WIN32)
      target_sources(${name} PRIVATE assets/mygis.manifest)
    endif()
    target_link_libraries(${name} PRIVATE mygis_core Qt6::Test)
    add_test(NAME ${name} COMMAND ${name})
  endfunction()
  add_gis_test(runtime_tests)
  add_gis_test(service_tests)
  add_gis_test(selection_tests)
  add_gis_test(export_tests)
  add_gis_test(profile_tests)
  add_gis_test(surface_tests)
  add_gis_test(terrain_tests)
  add_gis_test(relief_tests)
  add_gis_test(warp_tests)
  add_gis_test(navigation_tests)
  add_gis_test(regions_tests)
  add_gis_test(registration_tests)
  add_gis_test(quality_tests)
  add_gis_test(spectral_tests)
  add_gis_test(attribute_tests)
  add_gis_test(demo_tests)
  add_gis_test(format_tests)
  add_gis_test(table_tests)
  add_gis_test(portable_tests)
  add_gis_test(maps_tests)
  add_gis_test(reference_tests)
  add_gis_test(route_tests)
  add_gis_test(integrity_tests)
  add_gis_test(assignment_tests)
  add_gis_test(ui_tests)
  target_compile_definitions(ui_tests PRIVATE MYGIS_VERSION="${PROJECT_VERSION}")
  target_sources(ui_tests PRIVATE assets/ui.qrc)
  target_link_libraries(ui_tests PRIVATE mygis_ui)
  set_tests_properties(ui_tests PROPERTIES TIMEOUT 90)
  add_gis_test(studio_tests)
  target_compile_definitions(studio_tests PRIVATE MYGIS_VERSION="${PROJECT_VERSION}")
  target_sources(studio_tests PRIVATE assets/ui.qrc)
  target_link_libraries(studio_tests PRIVATE mygis_ui)
  set_tests_properties(studio_tests PROPERTIES TIMEOUT 120)
  add_gis_test(layout_tests)
  add_gis_test(series_tests)
  add_gis_test(classify_tests)
  add_gis_test(edit_tests)
  add_gis_test(render_tests)
  add_gis_test(project_tests)
  add_gis_test(raster_jobs_tests)
  add_gis_test(raster_tests)
  add_gis_test(vector_tests)
  add_gis_test(io_tests)
endif()

