project(EndlessOcean)

set(GAME_SOURCES
    ../../src/main.cpp
    src/game/main.cpp
    src/game/EndlessOceanScene.cpp
    src/game/Player.cpp
    src/game/ToonOcean.cpp
    src/game/tinyxml2.cpp
    src/game/ProceduralIsland.cpp
    src/game/InventorySystem.cpp
    src/game/IslandLayoutConfig.cpp
    src/game/IslandLootTables.cpp
)

add_executable(EndlessOcean_run ${GAME_SOURCES})

target_link_libraries(EndlessOcean_run PRIVATE engine)

target_include_directories(EndlessOcean_run PUBLIC 
    "include"
    "../../include"
)

set(RES_DIR ${CMAKE_CURRENT_SOURCE_DIR}/resources)

file(GLOB_RECURSE ENGINE_SHADERS CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/include/engine/shader/*"
)

# --- Asset Bundling ---
add_custom_command(
    OUTPUT
        ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
        ${CMAKE_CURRENT_BINARY_DIR}/boat.bin
        ${CMAKE_CURRENT_BINARY_DIR}/items.bin
        ${CMAKE_CURRENT_BINARY_DIR}/env.bin
    COMMAND asset_bundler ${CMAKE_SOURCE_DIR}/include/engine/shader ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
    COMMAND asset_bundler ${RES_DIR}/boats ${CMAKE_CURRENT_BINARY_DIR}/boat.bin
    COMMAND asset_bundler ${RES_DIR}/items ${CMAKE_CURRENT_BINARY_DIR}/items.bin
    COMMAND asset_bundler ${RES_DIR}/env ${CMAKE_CURRENT_BINARY_DIR}/env.bin
    DEPENDS asset_bundler ${ENGINE_SHADERS}
    COMMENT "Packing EndlessOcean game assets (shaders, boats)"
)

add_custom_target(${PROJECT_NAME}_BundleAssets ALL DEPENDS
    ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
    ${CMAKE_CURRENT_BINARY_DIR}/boat.bin
    ${CMAKE_CURRENT_BINARY_DIR}/items.bin
    ${CMAKE_CURRENT_BINARY_DIR}/env.bin
)

add_dependencies(EndlessOcean_run ${PROJECT_NAME}_BundleAssets)

# --- Copy assets to executable directory ---
add_custom_command(TARGET EndlessOcean_run POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/shaders.bin
        $<TARGET_FILE_DIR:EndlessOcean_run>/shaders.bin
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/items.bin
        $<TARGET_FILE_DIR:EndlessOcean_run>/items.bin
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/env.bin
        $<TARGET_FILE_DIR:EndlessOcean_run>/env.bin
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_BINARY_DIR}/boat.bin
        $<TARGET_FILE_DIR:EndlessOcean_run>/boat.bin
    COMMENT "Copying bundled assets to EndlessOcean executable directory"
)
