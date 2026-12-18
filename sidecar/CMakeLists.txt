cmake_minimum_required (VERSION 3.16)

project("openglove_ui_sidecar")
set_property(GLOBAL PROPERTY USE_FOLDERS ON)


# Deps
set(ASIO_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libraries/asio/asio/include")
set(OPENVR_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libraries/openvr/headers")
set(JSON_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libraries/nlohmann")
set(CROW_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/libraries/crow")
set(SIZEOF_VOIDP ${CMAKE_SIZEOF_VOID_P})

if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(PROCESSOR_ARCH "64")
elseif(CMAKE_SIZEOF_VOID_P EQUAL 4)
    set(PROCESSOR_ARCH "32")
endif()

if(WIN32)
    set(PLATFORM_NAME "win")
    set(SIDECAR_TARGET sidecar-x86_64-pc-windows-msvc)
    set(OPENVR_RUNTIME_LIB "${PROJECT_SOURCE_DIR}/libraries/openvr/bin/win64/openvr_api.dll")
elseif(UNIX AND NOT APPLE)
    set(PLATFORM_NAME "linux")
    # Tauri's naming convention for external binaries
    set(SIDECAR_TARGET sidecar-x86_64-unknown-linux-gnu)
    set(OPENVR_RUNTIME_LIB "${PROJECT_SOURCE_DIR}/libraries/openvr/bin/linux64/libopenvr_api.so")
elseif(APPLE)
    set(PLATFORM_NAME "osx")
endif()

find_library(OPENVR_LIB openvr_api HINTS "${CMAKE_CURRENT_SOURCE_DIR}/libraries/openvr/lib/${PLATFORM_NAME}${PROCESSOR_ARCH}/" NO_DEFAULT_PATH )

# Add source to this project's executable.
add_executable (${SIDECAR_TARGET} "main.cpp")
set_property(TARGET ${SIDECAR_TARGET} PROPERTY CXX_STANDARD 17)

target_compile_definitions(${SIDECAR_TARGET} PRIVATE ASIO_STANDALONE)
target_include_directories(${SIDECAR_TARGET} PUBLIC "${OPENVR_INCLUDE_DIR}" "${JSON_INCLUDE_DIR}" "${CROW_INCLUDE_DIR}" ${ASIO_INCLUDE_DIR})
target_link_libraries(${SIDECAR_TARGET} PUBLIC "${OPENVR_LIB}")

if(UNIX)
    find_package(Threads REQUIRED)
    target_link_libraries(${SIDECAR_TARGET} PRIVATE Threads::Threads)
    set_target_properties(${SIDECAR_TARGET} PROPERTIES BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN")
endif()

add_custom_command(TARGET ${SIDECAR_TARGET} POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${OPENVR_RUNTIME_LIB}"
    $<TARGET_FILE_DIR:${SIDECAR_TARGET}>)
