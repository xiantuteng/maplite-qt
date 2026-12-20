cmake_minimum_required(VERSION 3.16)
project(QtOpenLayers VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(QTOL_BUILD_TESTS "Build QtTest unit tests" ON)
option(QTOL_BUILD_DEMO "Build desktop demo application" ON)
set(QTOL_QT_VERSION "AUTO" CACHE STRING "Preferred Qt major version: AUTO, 6, 5")
set_property(CACHE QTOL_QT_VERSION PROPERTY STRINGS AUTO 6 5)

# ---------------------------------------------------------------------------
# Qt discovery
# ---------------------------------------------------------------------------
if(QTOL_QT_VERSION STREQUAL "6")
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network Sql Test)
    set(QTOL_QT_MAJOR 6)
elseif(QTOL_QT_VERSION STREQUAL "5")
    find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Network Sql Test)
    set(QTOL_QT_MAJOR 5)
else()
    find_package(Qt6 QUIET COMPONENTS Core Gui Widgets OpenGL OpenGLWidgets Network Sql Test)
    if(Qt6_FOUND)
        set(QTOL_QT_MAJOR 6)
    else()
        find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Widgets Network Sql Test)
        set(QTOL_QT_MAJOR 5)
    endif()
endif()

message(STATUS "QtOpenLayers: Building with Qt ${QTOL_QT_MAJOR}")

if(QTOL_QT_MAJOR EQUAL 6)
    set(QTOL_QT_LIBS Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets Qt6::Network Qt6::Sql)
    set(QTOL_QT_TEST_LIB Qt6::Test)
else()
    set(QTOL_QT_LIBS Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Sql)
    set(QTOL_QT_TEST_LIB Qt5::Test)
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
set(QTOL_EXTRA_LIBS ZLIB::ZLIB)
set(QTOL_EXTRA_DEFS "")

if(GDAL_FOUND AND TARGET GDAL::GDAL)
    message(STATUS "QtOpenLayers: Found GDAL")
    list(APPEND QTOL_EXTRA_LIBS GDAL::GDAL)
    list(APPEND QTOL_EXTRA_DEFS QTOL_HAVE_GDAL=1)
    set(HAVE_GDAL 1)
endif()
if(assimp_FOUND AND TARGET assimp::assimp)
    message(STATUS "QtOpenLayers: Found Assimp")
    list(APPEND QTOL_EXTRA_LIBS assimp::assimp)
    list(APPEND QTOL_EXTRA_DEFS QTOL_HAVE_ASSIMP=1)
    set(HAVE_ASSIMP 1)
endif()
if(PROJ_FOUND AND TARGET PROJ::proj)
    message(STATUS "QtOpenLayers: Found PROJ")
    list(APPEND QTOL_EXTRA_LIBS PROJ::proj)
    list(APPEND QTOL_EXTRA_DEFS QTOL_HAVE_PROJ=1)
    set(HAVE_PROJ 1)
endif()

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/QtOpenLayersConfig.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/include/qtopenlayers/QtOpenLayersConfig.h
    @ONLY
)

# ---------------------------------------------------------------------------
# Library
# ---------------------------------------------------------------------------
set(QTOL_SOURCES
    src/core/Coordinate.cpp
    src/core/Extent.cpp
    src/core/Projection.cpp
    src/core/TileGrid.cpp
    src/core/View.cpp
    src/core/Map.cpp
    src/qt/QtCompat.cpp
    src/qt/LayerListModel.cpp
    src/geom/Geometry.cpp
    src/feature/GeoJsonFormat.cpp
    src/source/VectorSource.cpp
    src/source/TileCoord.cpp
    src/source/ProceduralTileGenerator.cpp
    src/source/XYZTileSource.cpp
    src/source/OfflineDirectoryTileSource.cpp
    src/source/MBTilesTileSource.cpp
    src/reproj/TileReprojector.cpp
    src/format/MvtFormat.cpp
    src/source/VectorTileSource.cpp
    src/source/TerrainSource.cpp
    src/source/ModelLoader.cpp
    src/render/TerrainMeshBuilder.cpp
    src/render/RayPicker.cpp
    src/render/MapCamera.cpp
    src/render/MapRenderer.cpp
    src/layer/BaseLayer.cpp
    src/qt/MapWidget.cpp
    # Headers with Q_OBJECT must be listed for AUTOMOC.
    include/qtopenlayers/source/VectorSource.h
    include/qtopenlayers/source/XYZTileSource.h
    include/qtopenlayers/source/OfflineDirectoryTileSource.h
    include/qtopenlayers/source/MBTilesTileSource.h
    include/qtopenlayers/source/VectorTileSource.h
    include/qtopenlayers/core/View.h
    include/qtopenlayers/core/Map.h
    include/qtopenlayers/layer/BaseLayer.h
    include/qtopenlayers/qt/LayerListModel.h
    include/qtopenlayers/qt/MapWidget.h
)

add_library(QtOpenLayers STATIC ${QTOL_SOURCES})
add_library(qtopenlayers ALIAS QtOpenLayers)

target_include_directories(QtOpenLayers
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

target_link_libraries(QtOpenLayers PUBLIC ${QTOL_QT_LIBS} ${QTOL_EXTRA_LIBS})
target_compile_definitions(QtOpenLayers
    PUBLIC
        ${QTOL_EXTRA_DEFS}
        QTOL_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets"
)
if(APPLE)
    target_compile_definitions(QtOpenLayers PUBLIC GL_SILENCE_DEPRECATION)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(QTOL_BUILD_TESTS)
    enable_testing()

    function(qtol_add_test TEST_NAME TEST_SOURCE)
        add_executable(${TEST_NAME} ${TEST_SOURCE})
        target_link_libraries(${TEST_NAME} PRIVATE QtOpenLayers ${QTOL_QT_TEST_LIB})
        add_test(NAME ${TEST_NAME} COMMAND ${TEST_NAME})
        set_tests_properties(${TEST_NAME} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endfunction()

    qtol_add_test(test_compat_and_projection tests/test_compat_and_projection.cpp)
    qtol_add_test(test_geometry_and_geojson tests/test_geometry_and_geojson.cpp)
    qtol_add_test(test_view_map_and_layer_model tests/test_view_map_and_layer_model.cpp)
    qtol_add_test(test_tile_and_offline_sources tests/test_tile_and_offline_sources.cpp)
    qtol_add_test(test_tile_reprojection tests/test_tile_reprojection.cpp)
    qtol_add_test(test_vector_tile tests/test_vector_tile.cpp)
    qtol_add_test(test_terrain tests/test_terrain.cpp)
    qtol_add_test(test_model_loader_and_picker tests/test_model_loader_and_picker.cpp)
    qtol_add_test(test_camera_and_map_widget tests/test_camera_and_map_widget.cpp)
    qtol_add_test(test_functional_verification tests/test_functional_verification.cpp)
endif()

if(QTOL_BUILD_DEMO)
    add_executable(demo-qt-openlayers
        demo/main.cpp
        demo/MainWindow.cpp
        demo/MainWindow.h
    )
    target_link_libraries(demo-qt-openlayers PRIVATE QtOpenLayers)
    target_include_directories(demo-qt-openlayers PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/demo)
endif()
