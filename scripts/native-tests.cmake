function(configure_native_test target app)
    target_include_directories(${target} PRIVATE "$<TARGET_PROPERTY:${app},INCLUDE_DIRECTORIES>")
    target_compile_definitions(${target} PRIVATE "$<TARGET_PROPERTY:${app},COMPILE_DEFINITIONS>")
    target_compile_options(${target} PRIVATE "$<TARGET_PROPERTY:${app},COMPILE_OPTIONS>")
    target_link_libraries(${target} PRIVATE PrehistoricEngine)
    add_dependencies(${target} EngineResources)
    if (TARGET MonoRuntime)
        add_dependencies(${target} MonoRuntime)
    endif ()
endfunction()

include(scripts/fps-smoke.cmake)

# CMake supplies the executable location for single- and multi-config generators.
function(configure_render_test target app)
    configure_native_test(${target} ${app})
    file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/render-tests/$<CONFIG>/${target}.txt"
            CONTENT "$<TARGET_FILE:${target}>")
endfunction()

add_executable(VulkanPassLifetime EXCLUDE_FROM_ALL tests/vulkan_pass_lifetime.cpp)
configure_render_test(VulkanPassLifetime Prehistoric)

# Compile the actual application factory with an independent test entry point.
foreach (app IN ITEMS Prehistoric PrehistoricEditor)
    set(target "${app}RenderSmoke")
    get_target_property(app_sources ${app} SOURCES)
    add_executable(${target} EXCLUDE_FROM_ALL tests/render_smoke.cpp ${app_sources})
    configure_render_test(${target} ${app})
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(${target} PRIVATE PR_CUSTOM_ENTRY_POINT)
endforeach ()
target_compile_definitions(PrehistoricEditorRenderSmoke PRIVATE PREHISTORIC_EDITOR_CONTROLS)

option(PREHISTORIC_DESKTOP_TESTS "Register interactive Vulkan tests with CTest" OFF)
# Regenerate the test list even when switching the desktop suite back off.
enable_testing()
if (PREHISTORIC_DESKTOP_TESTS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    function(add_desktop_test name script)
        add_test(NAME ${name} COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/tests/${script}"
                --build-dir "${CMAKE_BINARY_DIR}" --config "$<CONFIG>" ${ARGN})
        set_tests_properties(${name} PROPERTIES LABELS desktop RUN_SERIAL TRUE TIMEOUT 1200)
    endfunction()
    add_desktop_test(RenderSmokeContract render_smoke_contract.py)
    add_desktop_test(VulkanPassLifetime temporal_render_smoke.py --vulkan-lifetime)
    add_desktop_test(PrehistoricEditorWorlds temporal_render_smoke.py
            --app PrehistoricEditor --world-suite --width 960 --height 540)
    foreach (app IN ITEMS Prehistoric PrehistoricEditor)
        add_desktop_test(${app}RenderControls temporal_render_smoke.py --app ${app} --render-controls)
        add_desktop_test(${app}VoxelScroll temporal_render_smoke.py --app ${app} --voxel-scroll)
    endforeach ()
endif ()
