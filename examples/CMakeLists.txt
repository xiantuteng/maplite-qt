cmake_minimum_required(VERSION 3.16)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    message(FATAL_ERROR "请从仓库根目录配置并启用 -DMLQT_BUILD_EXAMPLES=ON，例如：\n"
                        "  cmake -S . -B build-qt6 -G Ninja -DMLQT_BUILD_EXAMPLES=ON\n"
                        "  cmake --build build-qt6 --target example_01_quickstart")
endif()

function(mlqt_add_example EXAMPLE_TARGET EXAMPLE_SOURCE)
    add_executable(${EXAMPLE_TARGET} ${EXAMPLE_SOURCE})
    target_link_libraries(${EXAMPLE_TARGET} PRIVATE MapLiteQt::Core)
    if(APPLE)
        set_target_properties(${EXAMPLE_TARGET} PROPERTIES MACOSX_BUNDLE OFF)
    endif()
    if(WIN32)
        target_compile_options(${EXAMPLE_TARGET} PRIVATE /utf-8)
    endif()
endfunction()

mlqt_add_example(example_01_quickstart 01_quickstart/main.cpp)
mlqt_add_example(example_02_vector_styles 02_vector_styles/main.cpp)
mlqt_add_example(example_03_interactions_edit 03_interactions_edit/main.cpp)
mlqt_add_example(example_04_layers_offline 04_layers_offline/main.cpp)
mlqt_add_example(example_05_3d_terrain_models 05_3d_terrain_models/main.cpp)
mlqt_add_example(example_06_controls_export 06_controls_export/main.cpp)
