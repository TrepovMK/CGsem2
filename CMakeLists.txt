cmake_minimum_required(VERSION 3.31)
project(CG_Sem2)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_definitions(-DUNICODE -D_UNICODE)

add_executable(CG_Sem2
        src/GBuffer.cpp
        src/RenderingSystem.cpp
        src/main.cpp
        src/d3dUtil.cpp
        h/CameraConstants.h
        h/d3dUtil.h
        src/DirectXApp.cpp
        h/DirectXApp.h
        h/GBuffer.h
        src/InputDevice.cpp
        h/InputDevice.h
        h/Light.h
        h/Material.h
        h/MathHelper.h
        h/ObjectConstants.h
        src/Parser.cpp
        h/Parser.h
        h/RenderingSystem.h
        h/Submesh.h
        src/Terrain.cpp
        h/Terrain.h
        src/terrain.hlsl
        src/shaders.hlsl
        src/lighting.hlsl
        src/atmosphere.hlsli
        src/taa.hlsl
        src/motion.hlsli
        src/TgaLoader.cpp
        h/TgaLoader.h
        h/ThrowIfFailed.h
        src/Timer.cpp
        h/Timer.h
        h/UploadBuffer.h
        h/Vertex.h
        src/Window.cpp
        h/Window.h
)

target_compile_definitions(CG_Sem2 PRIVATE NOMINMAX)
target_link_libraries(CG_Sem2 PRIVATE d3d12 dxgi d3dcompiler windowscodecs ole32)
if(MSVC)
    target_compile_options(CG_Sem2 PRIVATE /utf-8)
endif()
set_source_files_properties(src/terrain.hlsl src/shaders.hlsl src/lighting.hlsl src/atmosphere.hlsli src/taa.hlsl src/motion.hlsli
        PROPERTIES HEADER_FILE_ONLY TRUE)
set_target_properties(CG_Sem2 PROPERTIES
        VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}/build")

include(CTest)
add_executable(TerrainGenerator tools/generate_terrain.cpp src/Terrain.cpp)
target_include_directories(TerrainGenerator PRIVATE h)
target_compile_definitions(TerrainGenerator PRIVATE NOMINMAX)
if(BUILD_TESTING)
    add_executable(TerrainTests tools/test_terrain.cpp src/Terrain.cpp)
    target_include_directories(TerrainTests PRIVATE h)
    target_compile_definitions(TerrainTests PRIVATE NOMINMAX)
    if(MSVC)
        target_compile_options(TerrainTests PRIVATE /UNDEBUG /utf-8)
    endif()
    add_test(NAME TerrainChecks COMMAND TerrainTests "${CMAKE_SOURCE_DIR}/assets/terrain")
endif()
