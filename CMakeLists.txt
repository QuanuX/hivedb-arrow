# Copyright (c) 2026 QuanuX
# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.31)
project(HiveDBArrow VERSION 0.2.0 LANGUAGES C CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
if(MSVC)
    set(CMAKE_CXX_STANDARD 20)
else()
    set(CMAKE_CXX_STANDARD 26)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(HiveDB 0.1.0 EXACT CONFIG REQUIRED)
find_package(HiveDBPluginApi 0.2.0 EXACT CONFIG REQUIRED)

get_target_property(defs HiveDB::hivedb INTERFACE_COMPILE_DEFINITIONS)
set(reader_only OFF)
if("HIVEDB_READER_ONLY=1" IN_LIST defs)
    set(reader_only ON)
endif()
if(DEFINED HIVEDB_READER_ONLY AND ((HIVEDB_READER_ONLY AND NOT reader_only)
                                  OR (reader_only AND NOT HIVEDB_READER_ONLY)))
    message(FATAL_ERROR "Selected HiveDB core mode conflicts with HIVEDB_READER_ONLY")
endif()

# Copyright (c) 2026 QuanuX
# SPDX-License-Identifier: AGPL-3.0-only
find_package(Arrow CONFIG REQUIRED)
if(TARGET Arrow::arrow_shared)
    set(hivedb_arrow_dependency Arrow::arrow_shared)
elseif(TARGET Arrow::arrow_static)
    set(hivedb_arrow_dependency Arrow::arrow_static)
else()
    message(FATAL_ERROR "Expected an Apache Arrow C++ shared or static CMake target")
endif()

add_library(hivedb_arrow STATIC src/arrow/arrow.cpp)
add_library(HiveDB::arrow ALIAS hivedb_arrow)
set_target_properties(hivedb_arrow PROPERTIES EXPORT_NAME arrow POSITION_INDEPENDENT_CODE ON)
target_link_libraries(hivedb_arrow PUBLIC HiveDB::hivedb ${hivedb_arrow_dependency})
target_include_directories(hivedb_arrow PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/plugins/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
install(TARGETS hivedb_arrow EXPORT HiveDBArrowTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES plugins/include/hivedb/arrow.hpp
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/hivedb")

target_link_libraries(hivedb_arrow PUBLIC HiveDB::plugin_api)

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}")
install(EXPORT ${PROJECT_NAME}Targets NAMESPACE HiveDB:: DESTINATION "${package_dir}")
configure_package_config_file(Config.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake" INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
    COMPATIBILITY ExactVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake" DESTINATION "${package_dir}")
install(FILES LICENSE NOTICE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/blake3/LICENSE_A2")
    install(DIRECTORY third_party/blake3 DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}"
        FILES_MATCHING PATTERN "LICENSE*")
endif()
