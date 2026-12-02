# Copyright (c) 2026 LG Electronics, Inc.
#
# SPDX-License-Identifier: Apache-2.0

# gtest comes prebuilt from the sysroot rather than from source, so
# webos_use_gtest() (which expects ${WEBOS_INSTALL_SRCDIR}/gtest) is not used.
if(NOT WEBOS_CONFIG_BUILD_TESTS)
    return()
endif()

pkg_check_modules(GTEST REQUIRED gtest_main)

include_directories(${GTEST_INCLUDE_DIRS})
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

file(GLOB TEST_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/Test*.cpp)

# The schemas as they will be installed, for tests that check an appinfo.json
# against the real one: on a build host getSchema() finds none and accepts all.
add_definitions(-DSAM_SOURCE_SCHEMA_DIR="${PROJECT_SOURCE_DIR}/files/schema/")

webos_add_test(sam_test
    SOURCES ${TEST_SOURCES}
    LIBRARIES ${CMAKE_PROJECT_NAME}-core ${LIBS} ${GTEST_LDFLAGS}
)
