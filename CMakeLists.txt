cmake_minimum_required(VERSION 3.16)
project(MapLiteQt VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(MLQT_BUILD_TESTS "Build QtTest unit tests" ON)
option(MLQT_BUILD_DEMO "Build desktop demo application" ON)
set(MLQT_QT_VERSION "AUTO" CACHE STRING "Preferred Qt major version: AUTO, 6, 5")
set_property(CACHE MLQT_QT_VERSION PROPERTY STRINGS AUTO 6 5)

# ---------------------------------------------------------------------------
# Qt discovery
# ---------------------------------------------------------------------------
if(MLQT_QT_VERSION STREQUAL "6")
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network Sql Test)
    set(MLQT_QT_MAJOR 6)
elseif(MLQT_QT_VERSION STREQUAL "5")
    find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Network Sql Test)
    set(MLQT_QT_MAJOR 5)
else()
    find_package(Qt6 QUIET COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network Sql Test)
    if(Qt6_FOUND)
        set(MLQT_QT_MAJOR 6)
    else()
        find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Network Sql Test)
        set(MLQT_QT_MAJOR 5)
    endif()
endif()

message(STATUS "MapLiteQt: Building with Qt ${MLQT_QT_MAJOR}")

if(MLQT_QT_MAJOR EQUAL 6)
    set(MLQT_QT_LIBS Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Network Qt6::Sql)
    set(MLQT_QT_TEST_LIB Qt6::Test)
else()
    set(MLQT_QT_LIBS Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Sql)
    set(MLQT_QT_TEST_LIB Qt5::Test)
endif()

# ---------------------------------------------------------------------------
# Optional dependencies
# ---------------------------------------------------------------------------
find_package(ZLIB REQUIRED)
find_package(GDAL QUIET)
find_package(assimp QUIET)
find_package(PROJ QUIET)

set(HAVE_GDAL 0)
set(HAVE_ASSIMP 0)
set(HAVE_PROJ 0)
set(MLQT_EXTRA_LIBS ZLIB::ZLIB)
set(MLQT_EXTRA_DEFS "")

if(GDAL_FOUND AND TARGET GDAL::GDAL)
    message(STATUS "MapLiteQt: Found GDAL")
    list(APPEND MLQT_EXTRA_LIBS GDAL::GDAL)
    list(APPEND MLQT_EXTRA_DEFS MLQT_HAVE_GDAL=1)
    set(HAVE_GDAL 1)
endif()
if(assimp_FOUND AND TARGET assimp::assimp)
    message(STATUS "MapLiteQt: Found Assimp")
    list(APPEND MLQT_EXTRA_LIBS assimp::assimp)
    list(APPEND MLQT_EXTRA_DEFS MLQT_HAVE_ASSIMP=1)
    set(HAVE_ASSIMP 1)
endif()
if(PROJ_FOUND AND TARGET PROJ::proj)
    message(STATUS "MapLiteQt: Found PROJ")
    list(APPEND MLQT_EXTRA_LIBS PROJ::proj)
    list(APPEND MLQT_EXTRA_DEFS MLQT_HAVE_PROJ=1)
    set(HAVE_PROJ 1)
endif()

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/MapLiteQtConfig.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/include/maplite/MapLiteQtConfig.h
    @ONLY
)

# ---------------------------------------------------------------------------
# Library
# ---------------------------------------------------------------------------
set(MLQT_SOURCES
    src/core/Coordinate.cpp
    src/core/Extent.cpp
    src/core/Projection.cpp
    src/core/Sphere.cpp
    src/core/TileGrid.cpp
    src/core/View.cpp
    src/core/Overlay.cpp
    src/core/Map.cpp
    src/qt/QtCompat.cpp
    src/qt/LayerListModel.cpp
    src/geom/Geometry.cpp
    src/feature/GeoJsonFormat.cpp
    src/format/WktFormat.cpp
    src/source/VectorSource.cpp
    src/source/ClusterSource.cpp
    src/source/TileWMSSource.cpp
    src/source/TileCoord.cpp
    src/source/ProceduralTileGenerator.cpp
    src/source/XYZTileSource.cpp
    src/source/OfflineDirectoryTileSource.cpp
    src/source/MBTilesTileSource.cpp
    src/reproj/TileReprojector.cpp
    src/format/MvtFormat.cpp
    src/format/GlyphFormat.cpp
    src/style/MapboxStyle.cpp
    src/source/VectorTileSource.cpp
    src/source/TerrainSource.cpp
    src/source/ModelLoader.cpp
    src/render/TerrainMeshBuilder.cpp
    src/render/RayPicker.cpp
    src/render/MapCamera.cpp
    src/render/MapRenderer.cpp
    src/render/VectorStyleRenderer.cpp
    src/render/VectorGlRenderer.cpp
    src/layer/BaseLayer.cpp
    src/interaction/Interaction.cpp
    src/control/Control.cpp
    src/qt/MapWidget.cpp
    src/qt/FrameRateMonitor.cpp
    # Headers with Q_OBJECT must be listed for AUTOMOC.
    include/maplite/source/VectorSource.h
    include/maplite/source/ClusterSource.h
    include/maplite/source/TileWMSSource.h
    include/maplite/source/XYZTileSource.h
    include/maplite/source/OfflineDirectoryTileSource.h
    include/maplite/source/MBTilesTileSource.h
    include/maplite/source/VectorTileSource.h
    include/maplite/source/TerrainSource.h
    include/maplite/core/View.h
    include/maplite/core/Overlay.h
    include/maplite/core/Map.h
    include/maplite/layer/BaseLayer.h
    include/maplite/interaction/Interaction.h
    include/maplite/control/Control.h
    include/maplite/qt/LayerListModel.h
    include/maplite/qt/MapWidget.h
    include/maplite/qt/FrameRateMonitor.h
)

add_library(MapLiteQt STATIC ${MLQT_SOURCES})
add_library(MapLiteQt::Core ALIAS MapLiteQt)
add_library(maplite-qt ALIAS MapLiteQt)
add_library(maplite ALIAS MapLiteQt)

target_include_directories(MapLiteQt
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(MapLiteQt PUBLIC ${MLQT_QT_LIBS} ${MLQT_EXTRA_LIBS})
target_compile_definitions(MapLiteQt
    PUBLIC
        ${MLQT_EXTRA_DEFS}
        MLQT_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
)
if(APPLE)
    target_compile_definitions(MapLiteQt PUBLIC GL_SILENCE_DEPRECATION)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(MLQT_BUILD_TESTS)
    enable_testing()

    function(mlqt_add_test TEST_NAME TEST_SOURCE)
        add_executable(${TEST_NAME} ${TEST_SOURCE})
        target_link_libraries(${TEST_NAME} PRIVATE MapLiteQt ${MLQT_QT_TEST_LIB})
        add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
        set_tests_properties(${TEST_NAME} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endfunction()

    mlqt_add_test(test_compat_and_projection tests/test_compat_and_projection.cpp)
    mlqt_add_test(test_geometry_and_geojson tests/test_geometry_and_geojson.cpp)
    mlqt_add_test(test_view_map_and_layer_model tests/test_view_map_and_layer_model.cpp)
    mlqt_add_test(test_tile_and_offline_sources tests/test_tile_and_offline_sources.cpp)
    mlqt_add_test(test_tile_reprojection tests/test_tile_reprojection.cpp)
    mlqt_add_test(test_vector_tile tests/test_vector_tile.cpp)
    mlqt_add_test(test_terrain tests/test_terrain.cpp)
    mlqt_add_test(test_model_loader_and_picker tests/test_model_loader_and_picker.cpp)
    mlqt_add_test(test_camera_and_map_widget tests/test_camera_and_map_widget.cpp)
    mlqt_add_test(test_frame_rate_monitor tests/test_frame_rate_monitor.cpp)
    mlqt_add_test(test_hidpi_display tests/test_hidpi_display.cpp)
    mlqt_add_test(test_functional_verification tests/test_functional_verification.cpp)
    mlqt_add_test(test_vector_style_symbols tests/test_vector_style_symbols.cpp)
    mlqt_add_test(test_ol_core_and_sphere tests/test_ol_core_and_sphere.cpp)
    mlqt_add_test(test_ol_geom_and_wkt tests/test_ol_geom_and_wkt.cpp)
    mlqt_add_test(test_ol_style_layer_and_sources tests/test_ol_style_layer_and_sources.cpp)
    mlqt_add_test(test_ol_overlay_interaction_control tests/test_ol_overlay_interaction_control.cpp)
endif()

if(MLQT_BUILD_DEMO)
    add_executable(demo-maplite-qt
        demo/main.cpp
        demo/MainWindow.cpp
        demo/MainWindow.h
    )
    target_link_libraries(demo-maplite-qt PRIVATE MapLiteQt)
    target_include_directories(demo-maplite-qt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/demo)
endif()
