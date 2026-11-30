# Set the project name
project(VolumetricClouds)

# Explicitly list all source files for the executable
set(GAME_SOURCES
    ../../src/main.cpp
    src/game/main.cpp
    src/game/VolumetricCloudsScene.cpp
)

# Create the executable
add_executable(VolumetricClouds_run ${GAME_SOURCES})

# Link against the main engine library
target_link_libraries(VolumetricClouds_run PRIVATE engine)

# Define include directories
target_include_directories(VolumetricClouds_run PUBLIC 
    "include"
    "../../include"
)

file(GLOB_RECURSE ENGINE_SHADERS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/include/engine/shader/*"
)

# --- Asset Bundling ---
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
    COMMAND asset_bundler ${CMAKE_SOURCE_DIR}/include/engine/shader ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
    DEPENDS asset_bundler ${ENGINE_SHADERS}
    COMMENT "Packing VolumetricClouds game assets (shaders)"
)

add_custom_target(${PROJECT_NAME}_BundleAssets ALL DEPENDS
    ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
)

add_dependencies(VolumetricClouds_run ${PROJECT_NAME}_BundleAssets)

# --- Copy assets to executable directory ---
add_custom_command(TARGET VolumetricClouds_run POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
        $<TARGET_FILE_DIR:VolumetricClouds_run>/shaders.bin
    COMMENT "Copying bundled assets to VolumetricClouds executable directory"
)