cmake_minimum_required(VERSION 3.20)
project(RayTracedGL1 CXX C)

set(CMAKE_CXX_STANDARD 23)

# Some embedders configure RTGL1 with empty CMake configuration flag cache
# entries. Keep non-Debug binaries production-optimized regardless, otherwise
# a nominal RelWithDebInfo build retains assertions and runs at Debug speed.
if (MSVC)
    add_compile_options(
        "$<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:/O2>"
        "$<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:/Ob2>"
        "$<$<CONFIG:MinSizeRel>:/O1>")
    add_compile_definitions("$<$<NOT:$<CONFIG:Debug>>:NDEBUG>")
    # names of functions for profilers and crash dumps, in a file of their own: the DLL stays as it is
    add_compile_options("$<$<CONFIG:Release>:/Zi>")
    add_link_options("$<$<CONFIG:Release>:/DEBUG>" "$<$<CONFIG:Release>:/OPT:REF>" "$<$<CONFIG:Release>:/OPT:ICF>")
endif()

string(TOUPPER "${CMAKE_BUILD_TYPE}" BUILD_TYPE )

include(CheckIPOSupported)
check_ipo_supported()
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)

# Vulkan
message(STATUS "Adding Vulkan. VulkanSDK: $ENV{VULKAN_SDK}")
find_package(Vulkan REQUIRED)
add_library(Vulkan INTERFACE)
target_include_directories(Vulkan INTERFACE ${Vulkan_INCLUDE_DIRS})
target_link_libraries(Vulkan INTERFACE ${Vulkan_LIBRARIES})

set(PublicHeaders 
    Include/RTGL1/RTGL1.h
)

set(Sources
    "Source/RTGL1.cpp"
    "Source/RTGL1A.cpp"
    "Source/VulkanDevice.cpp"
    "Source/VulkanDevice_Init.cpp"
    "Source/Buffer.cpp"
    "Source/Scene.cpp"
    "Source/PhysicalDevice.cpp"
    "Source/Queues.cpp"
    "Source/Swapchain.cpp"
    "Source/GlobalUniform.cpp"
    "Source/CommandBufferManager.cpp"
    "Source/ShaderManager.cpp"
    "Source/RayTracingPipeline.cpp"
    "Source/VertexCollector.cpp"
    "Source/ASManager.cpp"
    "Source/VertexCollectorFilter.cpp"
    "Source/ASBuilder.cpp"
    "Source/ScratchBuffer.cpp"
    "Source/Utils.cpp"
    "Source/PathTracer.cpp"
    "Source/Common.cpp"
    "Source/Matrix.cpp"
    "Source/Rasterizer.cpp"
    "Source/RasterizedDataCollector.cpp"
    "Source/Vma/vk_mem_alloc_imp.cpp"
    "Source/ImageLoader.cpp" 
    "Source/TextureManager.cpp" 
    "Source/MemoryAllocator.cpp" 
    "Source/SamplerManager.cpp" 
    "Source/TextureOverrides.cpp"
    "Source/TextureDescriptors.cpp" 
    "Source/TextureUploader.cpp"
    "Source/VertexCollectorFilterType.cpp"
    "Source/Generated/ShaderCommonCFramebuf.cpp" 
    "Source/Framebuffers.cpp"
    "Source/BlueNoise.cpp"
    "Source/ImageComposition.cpp"
    "Source/Tonemapping.cpp"
    "Source/LightManager.cpp"
    "Source/AutoBuffer.cpp"
    "Source/ASComponent.cpp"
    "Source/CubemapManager.cpp"
    "Source/CubemapUploader.cpp"
    "Source/GeomInfoManager.cpp"
    "Source/VertexPreprocessing.cpp"
    "Source/Denoiser.cpp"
    "Source/RasterizerPipelines.cpp"
    "Source/RenderCubemap.cpp"
    "Source/DepthCopying.cpp"
    "Source/RasterPass.cpp"
    "Source/SwapchainPass.cpp"
    "Source/InteractionOutlinePass.cpp"
    "Source/RgException.cpp"
    "Source/Bloom.cpp"
    "Source/Sharpening.cpp"
    "Source/DLSS.cpp"
    "Source/HaltonSequence.cpp"
    "Source/LensFlares.cpp"
    "Source/DecalManager.cpp"
    "Source/EffectBase.cpp"
    "Source/LightGrid.cpp"
    "Source/FSR.cpp"
    "Source/FfxApi.cpp"
    "Source/FrameGeneration.cpp"
    "Source/NrdDenoiser.cpp"
    "Source/HybridComposite.cpp"
    "Source/FirePass.cpp"
    "Source/Lightmap.cpp"
    "Source/LightmapUnwrap.cpp"
    "Source/StaticShadowMap.cpp"
    "Source/Vegetation.cpp"
    "Source/xatlas/xatlas.cpp"
    "Source/SharcCache.cpp"
    "Source/Benchmark.cpp"
    "Source/Stb/stb_image.cpp"
    "Source/Stb/stb_image_write.cpp"
    "Source/ImageLoaderDev.cpp"
    "Source/PortalList.cpp"
    "Source/RestirBuffers.cpp"
    "Source/Volumetric.cpp"
    "Source/DebugWindows.cpp"
    "Source/ScratchImmediate.cpp"
    "Source/GltfExporter.cpp"
    "Source/GltfImporter.cpp"
    "Source/FolderObserver.cpp"
    "Source/TextureExporter.cpp"
    "Source/TextureMeta.cpp"
    "Source/VulkanDevice_Dev.cpp"
    "Source/JsonParser.cpp"
    "Source/SceneMeta.cpp"
    "Source/LiveEditor.cpp"
    "Source/LiveEditorMap.cpp"
    "Source/LiveEditorPersistence.cpp"
    "Source/MapEntityEditor.cpp"
)



set(KTXSourceFolder Source/KTX/lib)

set(KTXSources
    "${KTXSourceFolder}/texture.c"
    "${KTXSourceFolder}/texture1.c"
    "${KTXSourceFolder}/texture2.c"
    "${KTXSourceFolder}/hashlist.c"
    "${KTXSourceFolder}/checkheader.c"
    "${KTXSourceFolder}/swap.c"
    "${KTXSourceFolder}/memstream.c"
    "${KTXSourceFolder}/filestream.c"
    "${KTXSourceFolder}/vkloader.c"
    "${KTXSourceFolder}/vk_funcs.c"
    "${KTXSourceFolder}/basisu/zstd/zstd.c"
    "${KTXSourceFolder}/dfdutils/createdfd.c"
    "${KTXSourceFolder}/dfdutils/interpretdfd.c"
    "${KTXSourceFolder}/dfdutils/queries.c"
    "${KTXSourceFolder}/dfdutils/vk2dfd.c"
)

option(RG_WITH_EXPORTS          "Compile library for export"                ON)

option(RG_WITH_SURFACE_WIN32    "Build with Win32 VkSurfaceKHR support"     OFF)
option(RG_WITH_SURFACE_METAL    "Build with Metal VkSurfaceKHR support"     OFF)
option(RG_WITH_SURFACE_WAYLAND  "Build with Wayland VkSurfaceKHR support"   OFF)
option(RG_WITH_SURFACE_XCB      "Build with Xcb VkSurfaceKHR support"       OFF)
option(RG_WITH_SURFACE_XLIB     "Build with Xlib VkSurfaceKHR support"      OFF)

option(RG_WITH_NVIDIA_DLSS      "Build RTGL1 with Nvidia DLSS"              OFF)
option(RG_WITH_IMGUI            "Build RTGL1 with ImGui debug windows"      ON)
option(RG_WITH_AMD_FSR          "Build RTGL1 with AMD FidelityFX SDK upscaling (FSR 4 / 3.1)" ON)
set(RG_FFX_SDK_PATH "$ENV{FFX_SDK_PATH}" CACHE PATH "Root of the AMD FidelityFX SDK v2.x")
option(RG_WITH_NVIDIA_NRD       "Use NVIDIA NRD (ReLAX) denoiser"           OFF)
set(RG_NRD_SDK_PATH "$ENV{NRD_SDK_PATH}" CACHE PATH "Root of an NRD v4.x checkout built with NRD_STATIC_LIBRARY=ON, NRD_NRI=ON (NRI as DLL)")
option(RG_WITH_NVIDIA_SHARC     "Use NVIDIA SHaRC radiance cache (shader-only SDK)" OFF)
set(RG_SHARC_SDK_PATH "$ENV{SHARC_SDK_PATH}" CACHE PATH "Root of the NVIDIA SHaRC SDK (include/SharcCommon.h)")

option(RG_WITH_EXAMPLES         "Build with examples executable"            ON)
option(RG_WITH_SHADERS          "Compile shaders during build"              ON)
option(RG_WITH_EDITOR_TESTS     "Build RT live editor persistence tests"     OFF)


# for KTX-Software
add_definitions(-DKHRONOS_STATIC -DLIBKTX)


# options to definitions
if (RG_WITH_EXPORTS)
    message(STATUS "RG_WITH_EXPORTS enabled. RTGL1 functions are exported.")
    add_definitions(-DRG_LIBRARY_EXPORTS)
endif()

if (RG_WITH_SURFACE_WIN32)
    message(STATUS "RG_WITH_SURFACE_WIN32 enabled")
    add_definitions(-DNOMINMAX)
    add_definitions(-DRG_USE_SURFACE_WIN32)
    add_definitions(-DVK_USE_PLATFORM_WIN32_KHR)
endif()
if (RG_WITH_SURFACE_METAL)
    message(STATUS "RG_WITH_SURFACE_METAL enabled")
    add_definitions(-DRG_USE_SURFACE_METAL)
    add_definitions(-DVK_USE_PLATFORM_METAL_EXT)
endif()
if (RG_WITH_SURFACE_WAYLAND)
    message(STATUS "RG_WITH_SURFACE_WAYLAND enabled")
    add_definitions(-DRG_USE_SURFACE_WAYLAND)
    add_definitions(-DVK_USE_PLATFORM_WAYLAND_KHR)
endif()
if (RG_WITH_SURFACE_XCB)
    message(STATUS "RG_WITH_SURFACE_XCB enabled")
    add_definitions(-DRG_USE_SURFACE_XCB)
    add_definitions(-DVK_USE_PLATFORM_XCB_KHR)
endif()
if (RG_WITH_SURFACE_XLIB)
    message(STATUS "RG_WITH_SURFACE_XLIB enabled")
    add_definitions(-DRG_USE_SURFACE_XLIB)
    add_definitions(-DVK_USE_PLATFORM_XLIB_KHR)
endif()


# Imgui
if (RG_WITH_IMGUI)
    message(STATUS "RG_WITH_IMGUI enabled")
    add_definitions(-DRG_USE_IMGUI)
    set(ImGuiSourceFolder Source/imgui)
    add_library(ImGui STATIC)
    target_sources(ImGui PRIVATE 
        ${ImGuiSourceFolder}/imgui_demo.cpp
        ${ImGuiSourceFolder}/imgui_draw.cpp
        ${ImGuiSourceFolder}/imgui_tables.cpp
        ${ImGuiSourceFolder}/imgui_widgets.cpp
        ${ImGuiSourceFolder}/imgui.cpp
        ${ImGuiSourceFolder}/backends/imgui_impl_vulkan.cpp
        ${ImGuiSourceFolder}/backends/imgui_impl_glfw.cpp
        Source/ImGuizmo/ImGuizmo.cpp
    )
    target_include_directories(ImGui PUBLIC ${ImGuiSourceFolder} ${ImGuiSourceFolder}/backends Source/ImGuizmo)
    # Use Vulkan and GLFW as ImGui backend
    target_link_libraries(ImGui PUBLIC Vulkan)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    add_subdirectory(Source/glfw)
    target_link_libraries(ImGui PRIVATE glfw)
    target_include_directories(ImGui PRIVATE glfw)
endif()


add_library(RayTracedGL1 SHARED  
    ${Sources}
    ${KTXSources}
    ${PublicHeaders}
)

# KTX
target_include_directories(RayTracedGL1 PRIVATE "Source/KTX/include")
# shared with the engine
target_include_directories(RayTracedGL1 PRIVATE "../shared")
# the table of items and weapons (inventory_shared.h)
target_include_directories(RayTracedGL1 PRIVATE "../sdk/game_shared")
target_include_directories(RayTracedGL1 PRIVATE "Source/KTX/include" "Source/KTX/other_include" "Source/KTX/lib/basisu/zstd")

# DLSS
if (RG_WITH_NVIDIA_DLSS)
    message(STATUS "RG_WITH_NVIDIA_DLSS enabled")
    add_definitions(-DRG_USE_NVIDIA_DLSS)

    if (DEFINED ENV{DLSS_SDK_PATH})
        message(STATUS "Found DLSS SDK: $ENV{DLSS_SDK_PATH}")
        target_include_directories(RayTracedGL1 PRIVATE "$ENV{DLSS_SDK_PATH}/include")
        if (WIN32)
            add_definitions(-DNV_WINDOWS)
            if (BUILD_TYPE STREQUAL "DEBUG")
                target_link_libraries(RayTracedGL1 PRIVATE "$ENV{DLSS_SDK_PATH}/lib/Windows_x86_64/x86_64/nvsdk_ngx_d_dbg.lib")
            else()
                target_link_libraries(RayTracedGL1 PRIVATE "$ENV{DLSS_SDK_PATH}/lib/Windows_x86_64/x86_64/nvsdk_ngx_d.lib")
            endif()
        else()
            target_link_libraries(RayTracedGL1 PRIVATE "$ENV{DLSS_SDK_PATH}/lib/Linux_x86_64/libnvsdk_ngx.a")
            target_link_libraries(RayTracedGL1 PRIVATE ${CMAKE_DL_LIBS})
        endif()
    else()
        message(FATAL_ERROR 
            "Can't find DLSS_SDK_PATH environment variable. "
            "Please, provide the path to https://github.com/NVIDIA/DLSS, to configure the library")
    endif()
endif()

# Vulkan
target_link_libraries(RayTracedGL1 PUBLIC Vulkan)
target_include_directories(RayTracedGL1 PUBLIC "Include")

# AMD FidelityFX SDK (headers only; signed DLLs are loaded at runtime)
if (RG_WITH_AMD_FSR)
    if (NOT WIN32)
        message(FATAL_ERROR "RG_WITH_AMD_FSR is implemented for Windows only")
    endif()
    if (NOT EXISTS "${RG_FFX_SDK_PATH}/Kits/FidelityFX/api/include/ffx_api.h")
        message(FATAL_ERROR "RG_FFX_SDK_PATH must point to the FidelityFX SDK v2.x root (got '${RG_FFX_SDK_PATH}')")
    endif()
    message(STATUS "RG_WITH_AMD_FSR enabled, SDK: ${RG_FFX_SDK_PATH}")
    add_definitions(-DRG_USE_AMD_FSR)
    target_include_directories(RayTracedGL1 PRIVATE
        "${RG_FFX_SDK_PATH}/Kits/FidelityFX/api/include"
        "${RG_FFX_SDK_PATH}/Kits/FidelityFX/upscalers/include"
        "${RG_FFX_SDK_PATH}/Kits/FidelityFX/framegeneration/include")
endif()

# NVIDIA NRD (static NRD with embedded SPIR-V, NRI.dll)
if (RG_WITH_NVIDIA_NRD)
    set(RG_NRI_PATH "${RG_NRD_SDK_PATH}/_Build/_deps/nri-src")
    if (NOT EXISTS "${RG_NRD_SDK_PATH}/Integration/NRDIntegration.hpp" OR NOT EXISTS "${RG_NRI_PATH}/Include/NRI.h")
        message(FATAL_ERROR "RG_NRD_SDK_PATH must point to a built NRD v4.x checkout (got '${RG_NRD_SDK_PATH}')")
    endif()
    message(STATUS "RG_WITH_NVIDIA_NRD enabled, SDK: ${RG_NRD_SDK_PATH}")
    add_definitions(-DRG_USE_NVIDIA_NRD)
    target_include_directories(RayTracedGL1 PRIVATE
        "${RG_NRD_SDK_PATH}/Include"
        "${RG_NRD_SDK_PATH}/Integration"
        "${RG_NRI_PATH}/Include")
    # NRD is static; NRI is a DLL (NRI.dll next to RayTracedGL1.dll), since it embeds its own VMA
    target_compile_definitions(RayTracedGL1 PRIVATE NRD_STATIC_LIBRARY=1)
    target_link_libraries(RayTracedGL1 PRIVATE
        "${RG_NRD_SDK_PATH}/_Bin/Release/NRD.lib"
        "${RG_NRD_SDK_PATH}/_Build/_deps/shadermake-build/Release/ShaderMakeBlob.lib"
        "${RG_NRD_SDK_PATH}/_Bin/Release/NRI.lib")
endif()

# NVIDIA SHaRC: headers are compiled into the shaders only, see GenerateShaders.py -sharc
set(RG_SHADERS_EXTRA_ARGS "")
if (RG_WITH_NVIDIA_SHARC)
    if (NOT EXISTS "${RG_SHARC_SDK_PATH}/include/SharcCommon.h")
        message(FATAL_ERROR "RG_SHARC_SDK_PATH must point to the SHaRC SDK root (got '${RG_SHARC_SDK_PATH}')")
    endif()
    message(STATUS "RG_WITH_NVIDIA_SHARC enabled, SDK: ${RG_SHARC_SDK_PATH}")
    add_definitions(-DRG_USE_NVIDIA_SHARC)
    set(RG_SHADERS_EXTRA_ARGS -sharc "${RG_SHARC_SDK_PATH}")
endif()

# Debug windows - ImGui
if (RG_WITH_IMGUI)
    target_link_libraries(RayTracedGL1 PRIVATE ImGui)
    target_include_directories(RayTracedGL1 PRIVATE ImGui)
    target_link_libraries(RayTracedGL1 PRIVATE glfw)
    target_include_directories(RayTracedGL1 PRIVATE glfw)
endif()

# Json parser - glaze
# its two dependencies come from this repository, not from the network
set(CPM_fmt_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Source/fmt")
set(CPM_nanorange_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Source/nanorange")
add_subdirectory(Source/glaze)
target_link_libraries(RayTracedGL1 PRIVATE glaze::glaze)

if (RG_WITH_EXAMPLES)
    message(STATUS "RG_WITH_EXAMPLES enabled")
    add_definitions(-DASSET_DIRECTORY="../")
    add_executable(RtglExample Tests/RtglTest.cpp)
    set_property(TARGET RtglExample PROPERTY CXX_STANDARD 20)
    target_link_libraries(RtglExample RayTracedGL1)
    target_link_libraries(RtglExample glfw)
    target_include_directories(RtglExample PUBLIC Tests/Libs/glm)
endif()

if (RG_WITH_EDITOR_TESTS)
    enable_testing()
    add_executable(RtglFolderObserverTests Tests/FolderObserverTests.cpp Source/FolderObserver.cpp)
    target_include_directories(RtglFolderObserverTests PRIVATE Source)
    if (MSVC)
        target_compile_options(RtglFolderObserverTests PRIVATE /UNDEBUG)
    endif()
    add_test(NAME RtglFolderObserverTests COMMAND RtglFolderObserverTests)
    add_executable(RtglLiveEditorPersistenceTests
        Tests/LiveEditorPersistenceTests.cpp
        Source/LiveEditorPersistence.cpp)
    target_include_directories(RtglLiveEditorPersistenceTests PRIVATE Source)
    target_compile_definitions(RtglLiveEditorPersistenceTests PRIVATE NOMINMAX)
    if (MSVC)
        target_compile_options(RtglLiveEditorPersistenceTests PRIVATE /UNDEBUG)
    endif()
    add_test(NAME RtglLiveEditorPersistenceTests COMMAND RtglLiveEditorPersistenceTests)
    add_executable(RtglTextureInheritanceTests Tests/TextureInheritanceTests.cpp)
    target_include_directories(RtglTextureInheritanceTests PRIVATE Source Include)
    target_link_libraries(RtglTextureInheritanceTests PRIVATE Vulkan)
    if (MSVC)
        target_compile_options(RtglTextureInheritanceTests PRIVATE /UNDEBUG)
    endif()
    add_test(NAME RtglTextureInheritanceTests COMMAND RtglTextureInheritanceTests)
    add_executable(RtglSceneInheritanceTests Tests/SceneInheritanceTests.cpp)
    target_include_directories(RtglSceneInheritanceTests PRIVATE Source Include)
    target_link_libraries(RtglSceneInheritanceTests PRIVATE Vulkan)
    if (MSVC)
        target_compile_options(RtglSceneInheritanceTests PRIVATE /UNDEBUG)
    endif()
    add_test(NAME RtglSceneInheritanceTests COMMAND RtglSceneInheritanceTests)
    add_executable(RtglEditorGltfParserTests
        Tests/EditorGltfParserTests.cpp
        Source/JsonParser.cpp)
    target_include_directories(RtglEditorGltfParserTests PRIVATE Source Include)
    target_link_libraries(RtglEditorGltfParserTests PRIVATE Vulkan glaze::glaze)
    target_compile_definitions(RtglEditorGltfParserTests PRIVATE NOMINMAX)
    if (MSVC)
        target_compile_options(RtglEditorGltfParserTests PRIVATE /UNDEBUG)
    endif()
    add_test(NAME RtglEditorGltfParserTests COMMAND RtglEditorGltfParserTests)
    add_executable(RtglLiveEditorLogicTests Tests/LiveEditorLogicTests.cpp)
    target_include_directories(RtglLiveEditorLogicTests PRIVATE Source Include)
    target_compile_definitions(RtglLiveEditorLogicTests PRIVATE NOMINMAX)
    if (MSVC)
        target_compile_options(RtglLiveEditorLogicTests PRIVATE /UNDEBUG)
    endif()
    add_test(NAME RtglLiveEditorLogicTests COMMAND RtglLiveEditorLogicTests)
    add_executable(RtglInteractionOutlineTests Tests/InteractionOutlineTests.cpp)
    target_include_directories(RtglInteractionOutlineTests PRIVATE Source Include)
    target_link_libraries(RtglInteractionOutlineTests PRIVATE Vulkan)
    target_compile_definitions(RtglInteractionOutlineTests PRIVATE NOMINMAX)
    if (MSVC)
        target_compile_options(RtglInteractionOutlineTests PRIVATE /UNDEBUG)
    endif()
    add_test(NAME RtglInteractionOutlineTests COMMAND RtglInteractionOutlineTests)
endif()

# VS hot-reload - disabled because of glaze
if (false)
if (MSVC AND WIN32 AND NOT MSVC_VERSION VERSION_LESS 142)
    target_link_options(RayTracedGL1 PRIVATE $<$<CONFIG:Debug>:/INCREMENTAL>)
    target_compile_options(RayTracedGL1 PRIVATE $<$<CONFIG:Debug>:/ZI>)

    target_link_options(RtglExample PRIVATE $<$<CONFIG:Debug>:/INCREMENTAL>)
    target_compile_options(RtglExample PRIVATE $<$<CONFIG:Debug>:/ZI>)
endif()
endif()

if (RG_WITH_SHADERS)
    message(STATUS "RG_WITH_SHADERS enabled")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    # Build shaders as custom target
    add_custom_target(Shaders
                      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/Source/Shaders/GenerateShaders.py -builddir ${CMAKE_CURRENT_BINARY_DIR}/shaders ${RG_SHADERS_EXTRA_ARGS}
                      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Source/Shaders)

    add_dependencies(RayTracedGL1 Shaders)
endif()
