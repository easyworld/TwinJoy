cmake_minimum_required(VERSION 3.22)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
set(PROJECT_VER "v1.8.1-dev")
project(twinjoy_${IDF_TARGET})

if(CONFIG_IDF_TARGET_ESP32C6)
    get_target_property(controller libble_app IMPORTED_LOCATION)
    set(adapter "${CMAKE_CURRENT_SOURCE_DIR}/tools/c6_controller.py")
    set(adapted "${CMAKE_BINARY_DIR}/twinjoy-c6/libble_app.a")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${controller}" "${adapter}")
    execute_process(COMMAND "${PYTHON}" "${adapter}" "${controller}" "${adapted}"
                            "${CMAKE_AR}" "${CMAKE_OBJCOPY}"
                    RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Cannot prepare the ESP32-C6 controller adapter")
    endif()
    set_property(TARGET libble_app PROPERTY IMPORTED_LOCATION "${adapted}")
endif()
