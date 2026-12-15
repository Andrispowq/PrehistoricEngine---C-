# Ninja applications share the bin directory. Stage Mono once per configuration.
set(mono_source "${CMAKE_CURRENT_SOURCE_DIR}/PrehistoricEngine/Dependencies/lib/Mono")
set(mono_destination "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
if(CMAKE_CONFIGURATION_TYPES AND CMAKE_GENERATOR MATCHES "Visual Studio|Multi-Config")
    string(APPEND mono_destination "/$<CONFIG>")
endif()
file(GLOB_RECURSE mono_files CONFIGURE_DEPENDS "${mono_source}/runtime/*")
set(mono_dll "${mono_destination}/mono-2.0-sgen.dll")
add_custom_command(OUTPUT "${mono_destination}/mono.stamp"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${mono_destination}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${mono_source}/mono-2.0-sgen.dll" "${mono_dll}"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${mono_source}/runtime" "${mono_destination}/Mono"
    COMMAND ${CMAKE_COMMAND} -E touch "${mono_destination}/mono.stamp"
    DEPENDS "${mono_source}/mono-2.0-sgen.dll" ${mono_files}
    VERBATIM)
add_custom_target(MonoRuntime DEPENDS "${mono_destination}/mono.stamp")
add_dependencies(FPSGame MonoRuntime)
