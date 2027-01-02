cmake_minimum_required(VERSION 3.16)
project(MapLiteQt VERSION 0.3.2 LANGUAGES CXX)

if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(MSVC)
    # Compile C/C++ sources and string literals as UTF-8; otherwise MSVC decodes
    # UTF-8 source files with the system ANSI code page and Chinese UI text is
    # garbled. RC keeps its own code page handling.
    add_compile_options("$<$<OR:$<COMPILE_LANGUAGE:C>,$<COMPILE_LANGUAGE:CXX>>:/utf-8>")
endif()
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(MLQT_BUILD_TESTS "Build QtTest unit tests" ON)
option(MLQT_BUILD_DEMO "Build desktop demo application" ON)
option(MLQT_BUILD_EXAMPLES "Build SDK usage examples" OFF)
option(MLQT_ENABLE_DRACO "Decode KHR_draco_mesh_compression when Draco is available" ON)
option(MLQT_DEMO_MACOS_BUNDLE "Build the demo as a macOS .app bundle" OFF)
option(MLQT_WIN7_COMPAT "Target Windows 7 SP1 and later (use with Qt 5 builds)" OFF)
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
set(HAVE_DRACO 0)
if(MLQT_ENABLE_DRACO)
    find_path(DRACO_INCLUDE_DIR NAMES draco/compression/decode.h
              HINTS /opt/homebrew/include /usr/local/include /usr/include)
    find_library(DRACO_LIBRARY NAMES draco
                 HINTS /opt/homebrew/lib /usr/local/lib /usr/lib)
    if(DRACO_INCLUDE_DIR AND DRACO_LIBRARY)
        message(STATUS "MapLiteQt: Found Draco (${DRACO_LIBRARY})")
        list(APPEND MLQT_EXTRA_LIBS ${DRACO_LIBRARY})
        list(APPEND MLQT_EXTRA_DEFS MLQT_HAVE_DRACO=1)
        set(HAVE_DRACO 1)
    else()
        message(STATUS "MapLiteQt: Draco not found; KHR_draco_mesh_compression disabled")
    endif()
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
    src/core/Ecef.cpp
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
    src/geom/GeometryOps.cpp
    src/feature/GeoJsonFormat.cpp
    src/format/WktFormat.cpp
    src/source/VectorSource.cpp
    src/source/ClusterSource.cpp
    src/source/TileWMSSource.cpp
    src/source/ServiceParsers.cpp
src/source/ImageryServices.cpp
src/source/ZarrArray.cpp
    src/source/TileWMTSSource.cpp
    src/source/TileCoord.cpp
    src/source/TileSource.cpp
    src/source/ProceduralTileGenerator.cpp
    src/source/XYZTileSource.cpp
    src/source/ImageTileSource.cpp
    src/source/CanvasTileSource.cpp
    src/source/OfflineDirectoryTileSource.cpp
    src/source/MBTilesTileSource.cpp
    src/reproj/TileReprojector.cpp
    src/format/MvtFormat.cpp
    src/format/VectorFormats.cpp
    src/format/GlyphFormat.cpp
    src/style/MapboxStyle.cpp
    src/style/StyleExpression.cpp
    src/style/RasterStyle.cpp
    src/style/LabelDeclutter.cpp
    src/style/RichText.cpp
    src/source/VectorTileSource.cpp
    src/source/TerrainSource.cpp
    src/source/ModelLoader.cpp
    src/source/Tiles3D/Tileset.cpp
    src/source/Tiles3D/TileContent.cpp
    src/source/Tiles3D/GltfLoader.cpp
    src/source/Tiles3D/Tile3DSource.cpp
    src/source/Tiles3D/Tile3DTraversal.cpp
    src/render/TerrainMeshBuilder.cpp
    src/render/RayPicker.cpp
    src/render/MapCamera.cpp
    src/render/MapRenderer.cpp
    src/render/GlobeCamera.cpp
    src/render/Tile3DRenderer.cpp
    src/render/VectorStyleRenderer.cpp
src/render/HeatmapRenderer.cpp
    src/render/WindFieldRenderer.cpp
    src/render/GpuPointRenderer.cpp
    src/render/VectorGlRenderer.cpp
    src/layer/BaseLayer.cpp
src/layer/HeatmapLayer.cpp
    src/layer/WindFieldLayer.cpp
    src/layer/GpuPointLayer.cpp
    src/interaction/Interaction.cpp
    src/interaction/FeatureAnimation.cpp
    src/control/Control.cpp
    src/qt/MapWidget.cpp
    src/qt/FrameRateMonitor.cpp
    src/qt/MapControls.cpp
    src/qt/MapSyncGroup.cpp
    # Headers with Q_OBJECT must be listed for AUTOMOC.
    include/maplite/source/VectorSource.h
    include/maplite/source/ClusterSource.h
    include/maplite/source/TileWMSSource.h
    include/maplite/source/TileWMTSSource.h
    include/maplite/source/TileSource.h
    include/maplite/source/XYZTileSource.h
    include/maplite/source/ImageTileSource.h
    include/maplite/source/CanvasTileSource.h
    include/maplite/source/OfflineDirectoryTileSource.h
    include/maplite/source/MBTilesTileSource.h
    include/maplite/source/VectorTileSource.h
    include/maplite/source/TerrainSource.h
    include/maplite/source/Tiles3D/Tile3DSource.h
    include/maplite/core/View.h
    include/maplite/core/Overlay.h
    include/maplite/core/Map.h
    include/maplite/layer/BaseLayer.h
include/maplite/layer/HeatmapLayer.h
    include/maplite/layer/WindFieldLayer.h
    include/maplite/layer/GpuPointLayer.h
    include/maplite/interaction/Interaction.h
    include/maplite/interaction/FeatureAnimation.h
    include/maplite/control/Control.h
    include/maplite/qt/LayerListModel.h
    include/maplite/qt/MapWidget.h
    include/maplite/qt/FrameRateMonitor.h
    include/maplite/qt/MapControls.h
    include/maplite/qt/MapSyncGroup.h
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
if(HAVE_DRACO)
    target_include_directories(MapLiteQt PRIVATE ${DRACO_INCLUDE_DIR})
endif()

target_link_libraries(MapLiteQt PUBLIC ${MLQT_QT_LIBS} ${MLQT_EXTRA_LIBS})
target_compile_definitions(MapLiteQt
    PUBLIC
        ${MLQT_EXTRA_DEFS}
        $<BUILD_INTERFACE:MLQT_ASSETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets">
)
if(APPLE)
    target_compile_definitions(MapLiteQt PUBLIC GL_SILENCE_DEPRECATION)
endif()
if(WIN32 AND MLQT_WIN7_COMPAT)
    target_compile_definitions(MapLiteQt PUBLIC WINVER=0x0601 _WIN32_WINNT=0x0601)
endif()

# ---------------------------------------------------------------------------
# Install / SDK package export
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS MapLiteQt
    EXPORT MapLiteQtTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    FILES_MATCHING PATTERN "*.h" PATTERN "*.hpp"
)

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/include/maplite/MapLiteQtConfig.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/maplite
)

set(MLQT_CMAKE_CONFIG_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/MapLiteQt")

install(EXPORT MapLiteQtTargets
    FILE MapLiteQtTargets.cmake
    NAMESPACE MapLiteQt::
    DESTINATION ${MLQT_CMAKE_CONFIG_DIR}
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/MapLiteQtConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/MapLiteQtConfig.cmake
    INSTALL_DESTINATION ${MLQT_CMAKE_CONFIG_DIR}
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/MapLiteQtConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/MapLiteQtConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/MapLiteQtConfigVersion.cmake
    DESTINATION ${MLQT_CMAKE_CONFIG_DIR}
)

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
    mlqt_add_test(test_3dtiles tests/test_3dtiles.cpp)
    mlqt_add_test(test_ol_source_lifecycle tests/test_ol_source_lifecycle.cpp)
    mlqt_add_test(test_ol_tile_layers tests/test_ol_tile_layers.cpp)
    mlqt_add_test(test_ol_vector_tile_layer tests/test_ol_vector_tile_layer.cpp)
    mlqt_add_test(test_ol_control_host tests/test_ol_control_host.cpp)
    mlqt_add_test(test_ol_view_animation_padding tests/test_ol_view_animation_padding.cpp)
    mlqt_add_test(test_ol_export_and_state tests/test_ol_export_and_state.cpp)
    mlqt_add_test(test_ol_vector_formats_and_ops tests/test_ol_vector_formats_and_ops.cpp)
    mlqt_add_test(test_ol_measure tests/test_ol_measure.cpp)
    mlqt_add_test(test_ol_overlay_host tests/test_ol_overlay_host.cpp)
    mlqt_add_test(test_ol_style_expression tests/test_ol_style_expression.cpp)
    mlqt_add_test(test_ol_ui_controls tests/test_ol_ui_controls.cpp)
    mlqt_add_test(test_ol_cluster_integration tests/test_ol_cluster_integration.cpp)
    mlqt_add_test(test_ol_selection_navigation tests/test_ol_selection_navigation.cpp)
    mlqt_add_test(test_ol_image_layer tests/test_ol_image_layer.cpp)
    mlqt_add_test(test_ol_wms tests/test_ol_wms.cpp)
    mlqt_add_test(test_ol_style_enhancements tests/test_ol_style_enhancements.cpp)
    mlqt_add_test(test_ol_editing_drop tests/test_ol_editing_drop.cpp)
    mlqt_add_test(test_ol_raster_style tests/test_ol_raster_style.cpp)
    mlqt_add_test(test_ol_map_sync tests/test_ol_map_sync.cpp)
    mlqt_add_test(test_ol_wmts tests/test_ol_wmts.cpp)
    mlqt_add_test(test_ol_feature_animation tests/test_ol_feature_animation.cpp)
    mlqt_add_test(test_ol_projections tests/test_ol_projections.cpp)
    mlqt_add_test(test_ol_service_parsers tests/test_ol_service_parsers.cpp)
    mlqt_add_test(test_ol_labels_style tests/test_ol_labels_style.cpp)
    mlqt_add_test(test_ol_layer_clip_canvas tests/test_ol_layer_clip_canvas.cpp)
    mlqt_add_test(test_ol_heatmap tests/test_ol_heatmap.cpp)
    mlqt_add_test(test_ol_wind_field tests/test_ol_wind_field.cpp)
    mlqt_add_test(test_ol_gpu_points tests/test_ol_gpu_points.cpp)
    mlqt_add_test(test_ol_custom_tile_grid tests/test_ol_custom_tile_grid.cpp)
    mlqt_add_test(test_ol_raster_geo_misc tests/test_ol_raster_geo_misc.cpp)
endif()

if(MLQT_BUILD_DEMO)
    set(MLQT_DEMO_SOURCES
        demo/main.cpp
        demo/MainWindow.cpp
        demo/MainWindow.h
        demo/DemoAssets.h
        demo/resources.qrc
        demo/SdkDemoSections.cpp
        demo/SdkDemosViewLayer.cpp
        demo/SdkDemosSourceRaster.cpp
        demo/SdkDemosDataStyle.cpp
        demo/SdkDemosInteractionUi.cpp
    )
    if(WIN32)
        configure_file(
            ${CMAKE_CURRENT_SOURCE_DIR}/packaging/icons/maplite-qt.ico
            ${CMAKE_CURRENT_BINARY_DIR}/maplite-qt.ico
            COPYONLY
        )
        configure_file(
            ${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/demo.rc.in
            ${CMAKE_CURRENT_BINARY_DIR}/demo.rc
            @ONLY
        )
        list(APPEND MLQT_DEMO_SOURCES ${CMAKE_CURRENT_BINARY_DIR}/demo.rc)
    endif()

    add_executable(demo-maplite-qt ${MLQT_DEMO_SOURCES})
    target_link_libraries(demo-maplite-qt PRIVATE MapLiteQt)
    target_include_directories(demo-maplite-qt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/demo)

    if(WIN32)
        set_target_properties(demo-maplite-qt PROPERTIES WIN32_EXECUTABLE TRUE)
        if(MLQT_QT_MAJOR EQUAL 5)
            target_link_libraries(demo-maplite-qt PRIVATE Qt5::WinMain)
        endif()
    endif()

    if(APPLE AND MLQT_DEMO_MACOS_BUNDLE)
        set_target_properties(demo-maplite-qt PROPERTIES
            MACOSX_BUNDLE TRUE
            MACOSX_BUNDLE_BUNDLE_NAME "MapLiteQt Demo"
            MACOSX_BUNDLE_GUI_IDENTIFIER "com.maplite.qt.demo"
            MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in"
        )
    endif()

    install(TARGETS demo-maplite-qt
        RUNTIME DESTINATION bin
        BUNDLE DESTINATION .
    )

    add_executable(manual_3dtiles_render tests/manual_3dtiles_render.cpp)
    target_link_libraries(manual_3dtiles_render PRIVATE MapLiteQt)
    add_executable(benchmark_3dtiles tests/benchmark_3dtiles.cpp)
    target_link_libraries(benchmark_3dtiles PRIVATE MapLiteQt)
endif()

if(MLQT_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
