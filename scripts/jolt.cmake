# Jolt 5.7.0. Keep the same pinned source tree for both generators.
set(root "${CMAKE_CURRENT_LIST_DIR}/../build")
file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/jolt-revision.txt" version LIMIT_COUNT 1)
set(jolt_dir "${root}/JoltPhysics-${version}")
if(NOT EXISTS "${jolt_dir}/Jolt/Jolt.h")
    file(MAKE_DIRECTORY "${root}")
    set(archive "${root}/jolt-${version}.tar.gz")
    file(DOWNLOAD "https://codeload.github.com/jrouwe/JoltPhysics/tar.gz/${version}"
        "${archive}" TLS_VERIFY ON
        EXPECTED_HASH SHA256=4a6b3fed152fd0fa3d9a855f0e8ed06e74ecd5fa1021ae2e1fc3249c30d769bd)
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${root}"
        PATTERNS "JoltPhysics-${version}/Jolt/*" "JoltPhysics-${version}/LICENSE")
endif()
if(NOT CMAKE_SCRIPT_MODE_FILE)
    file(GLOB_RECURSE sources "${jolt_dir}/Jolt/*.cpp")
    add_library(Jolt STATIC ${sources})
    target_include_directories(Jolt PUBLIC "${jolt_dir}")
    target_precompile_headers(Jolt PRIVATE <Jolt/Jolt.h>)
endif()
