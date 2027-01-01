cmake_minimum_required(VERSION 3.24)

set(CMAKE_BUILD_TYPE_INIT "Release")
set(CMAKE_CXX_STANDARD 20)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})

# CUDA MUST be enabled here before OWL's embed_ptx macro is defined/called
project(SlimOptix LANGUAGES CXX CUDA)

# Embed file & line numbers into PTX/OptiX-IR for compute-sanitizer
set(CMAKE_CUDA_FLAGS "${CMAKE_CUDA_FLAGS} -lineinfo")

# iw - only include OWL if we build this sample standalone (if we build
# it as part of the parent directory this will already be defined)
if (NOT(TARGET owl::owl))
    add_subdirectory(submodules/owl builddir-owl EXCLUDE_FROM_ALL)
endif()
include(${CMAKE_CURRENT_LIST_DIR}/cmake/samplesCommon.cmake)
if (NOT(TARGET miniScene))
    add_subdirectory(submodules/miniScene builddir-miniScene EXCLUDE_FROM_ALL)
endif()

embed_optixir(
        OUTPUT_TARGET renderer_optix_optixir
        OPTIXIR_LINK_LIBRARIES owl::owl
        SOURCES src/slim/renderer/renderer_optix.cu
)

add_executable(SlimOptix WIN32 src/examples/SlimOptix.cu)
target_link_libraries(SlimOptix PRIVATE
        owl::owl_static
        renderer_optix_optixir
        miniScene
)
target_compile_definitions(SlimOptix
        PRIVATE
        -DNON_OPTIX,
        # where to look for the default model(s)
        -DSAMPLES_DATA_DIR=\"${SAMPLES_DATA_DIR}\")
#project(02_Geometry)
#add_executable(02_Geometry WIN32 src/examples/02_Geometry.cpp)
#
#project(03_BlinnPhong)
#add_executable(03_BlinnPhong WIN32 src/examples/03_BlinnPhong.cpp)
#
#project(04_GlassMirror)
#add_executable(04_GlassMirror WIN32 src/examples/04_GlassMirror.cpp)
#
#project(05_PBR)
#add_executable(05_PBR WIN32 src/examples/05_PBR.cpp)
#
#project(06_AreaLights)
#add_executable(06_AreaLights WIN32 src/examples/06_AreaLights.cpp)
#
#project(07_Meshes)
#add_executable(07_Meshes WIN32 src/examples/07_Meshes.cpp)
#
#project(bvh_test)
#add_executable(bvh_test WIN32 src/examples/bvh_test.cpp)

project(obj2mesh)
add_executable(obj2mesh src/obj2mesh.cpp)

project(bmp2texture)
add_executable(bmp2texture src/bmp2texture.cpp)
