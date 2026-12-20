function(mlqt_add_test name)
    add_executable(${name} ${ARGN})
    target_link_libraries(${name} PRIVATE maplite ${MLQT_QT_PACKAGE}::Test)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

mlqt_add_test(test_compat_and_projection test_compat_and_projection.cpp)
mlqt_add_test(test_geometry_and_geojson test_geometry_and_geojson.cpp)
