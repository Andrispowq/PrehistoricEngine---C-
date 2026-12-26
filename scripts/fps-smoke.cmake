# These tests load FPSGame worlds through the real renderer and scene loader.
set(practice_sources FPSGame/src/practice/PracticeSession.cpp FPSGame/src/practice/ViewModel.cpp)
add_executable(FPSGameSmoke EXCLUDE_FROM_ALL ${practice_sources} tests/fps_game_smoke.cpp FPSGame/src/GameLayer.cpp)
add_executable(FPSEditorSmoke EXCLUDE_FROM_ALL ${practice_sources} tests/fps_editor_smoke.cpp
    PrehistoricEditor/src/EditorLayer.cpp PrehistoricEditor/src/panels/SceneHierarchyPanel.cpp)

function(configure_fps_test target app)
    target_include_directories(${target} PRIVATE "$<TARGET_PROPERTY:${app},INCLUDE_DIRECTORIES>")
    target_compile_definitions(${target} PRIVATE "$<TARGET_PROPERTY:${app},COMPILE_DEFINITIONS>")
    target_compile_options(${target} PRIVATE "$<TARGET_PROPERTY:${app},COMPILE_OPTIONS>")
    target_link_libraries(${target} PRIVATE PrehistoricEngine)
    add_dependencies(${target} FPSGame)
    set_property(TARGET ${target} PROPERTY VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/FPSGame")
endfunction()

add_executable(WorldPersistenceSmoke EXCLUDE_FROM_ALL tests/world_persistence_smoke.cpp)
configure_fps_test(WorldPersistenceSmoke FPSGame)
configure_fps_test(FPSGameSmoke FPSGame)
configure_fps_test(FPSEditorSmoke PrehistoricEditor)

add_executable(VoxelBenchmark EXCLUDE_FROM_ALL tests/voxel_benchmark.cpp)
target_include_directories(VoxelBenchmark PRIVATE "$<TARGET_PROPERTY:FPSGame,INCLUDE_DIRECTORIES>")
target_compile_definitions(VoxelBenchmark PRIVATE "$<TARGET_PROPERTY:FPSGame,COMPILE_DEFINITIONS>")
target_compile_options(VoxelBenchmark PRIVATE "$<TARGET_PROPERTY:FPSGame,COMPILE_OPTIONS>")
target_link_libraries(VoxelBenchmark PRIVATE PrehistoricEngine)
add_dependencies(VoxelBenchmark EngineResources)
