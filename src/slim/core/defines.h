#pragma once

#if defined(__clang__)
    #define COMPILER_CLANG 1
    #define COMPILER_CLANG_OR_GCC 1
#elif defined(__GNUC__) || defined(__GNUG__)
    #define COMPILER_GCC 1
    #define COMPILER_CLANG_OR_GCC 1
    #include <new>
#elif defined(_MSC_VER)
    #define COMPILER_MSVC 1
#endif

#ifdef __CUDACC__
    #ifndef NDEBUG
        #include <stdio.H>
        #include <stdlib.H>
        inline void gpuAssert(cudaError_t code, const char *file, int line, bool abort=true) {
            if (code != cudaSuccess) {
                fprintf(stderr,"GPUassert: %s %s %d\n", cudaGetErrorString(code) , file, line);
                if (abort) exit(code);
            }
        }
        #define gpuErrchk(ans) { gpuAssert((ans), __FILE__, __LINE__); }
        #ifndef XPU
            #define XPU __device__ __host__
        #endif
        #ifndef INLINE_XPU
            #define INLINE_XPU __device__ __host__
        #endif
        #ifndef INLINE
            #define INLINE
        #endif
    #else
        #ifndef XPU
            #define XPU __device__ __host__
        #endif
        #ifndef INLINE_XPU
            #define INLINE_XPU __device__ __host__ __forceinline__
        #endif
        #ifndef INLINE
            #define INLINE __forceinline__
        #endif
        #define gpuErrchk(ans) (ans);
    #endif

    #define checkErrors() gpuErrchk(cudaPeekAtLastError())
    #define uploadConstant(cpu_ptr, constant)      gpuErrchk(cudaMemcpyToSymbol(constant, cpu_ptr, sizeof(constant)))
    #define uploadNto(cpu_ptr, gpu_ptr, N, offset) gpuErrchk(cudaMemcpy(&((gpu_ptr)[(offset)]), (cpu_ptr), sizeof((cpu_ptr)[0]) * (N), cudaMemcpyHostToDevice))
    #define uploadN(  cpu_ptr, gpu_ptr, N        ) gpuErrchk(cudaMemcpy(&((gpu_ptr)[0])       , (cpu_ptr), sizeof((cpu_ptr)[0]) * (N), cudaMemcpyHostToDevice))
    #define downloadN(gpu_ptr, cpu_ptr, N)         gpuErrchk(cudaMemcpy((cpu_ptr), &((gpu_ptr)[0])       , sizeof((cpu_ptr)[0]) * (N), cudaMemcpyDeviceToHost))
    #define downloadNto(gpu_ptr,cpu_ptr,N, offset) gpuErrchk(cudaMemcpy((cpu_ptr), &((gpu_ptr)[(offset)]), sizeof((cpu_ptr)[0]) * (N), cudaMemcpyDeviceToHost))
    #define setDataOnGPU(gpu_ptr, data, N)         gpuErrchk(cudaMemset((gpu_ptr), (data),                 sizeof((gpu_ptr)[0]) * (N)))
#else
    #ifndef XPU
        #define XPU
    #endif
    #ifndef INLINE
        #if (defined(SLIMMER) || !defined(NDEBUG))
            #define INLINE
        #elif defined(COMPILER_MSVC)
            #define INLINE inline __forceinline
        #elif defined(COMPILER_CLANG_OR_GCC)
            #define INLINE inline __attribute__((always_inline))
        #else
            #define INLINE inline
        #endif
    #endif
    #ifndef INLINE_XPU
        #define INLINE_XPU INLINE
    #endif
#endif

#if defined(COMPILER_CLANG)
    #define likely(x)   __builtin_expect(x, true)
    #define unlikely(x) __builtin_expect_with_probability(x, false, 0.95)
#else
    #define likely(x)   x
    #define unlikely(x) x
#endif

#ifdef COMPILER_CLANG
    #define ENABLE_FP_CONTRACT \
        _Pragma("clang diagnostic push") \
        _Pragma("clang diagnostic ignored \"-Wunknown-pragmas\"") \
        _Pragma("STDC FP_CONTRACT ON") \
        _Pragma("clang diagnostic pop")
#else
    #define ENABLE_FP_CONTRACT
#endif

#ifdef FP_FAST_FMAF
    #define fast_mul_add(a, b, c) fmaf(a, b, c)
#else
    ENABLE_FP_CONTRACT
    #define fast_mul_add(a, b, c) ((a) * (b) + (c))
#endif

#ifndef signbit
    #define signbit std::signbit
#endif

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned long int  u32;
typedef unsigned long long u64;
typedef signed   short     i16;
typedef signed   long int  i32;

typedef float  f32;
typedef double f64;

#define Max(a, b) ((a) > (b) ? (a) : (b))
#define Min(a, b) ((a) < (b) ? (a) : (b))

#ifndef CANVAS_COUNT
#define CANVAS_COUNT 2
#endif

#define FONT_WIDTH 9
#define FONT_HEIGHT 12

#define EPS 0.0001f
#define HALF_SQRT2 0.70710678118f
#define SQRT2 1.41421356237f
#define SQRT3 1.73205080757f

#define PI (3.14159265f)
#define TAU (2.0f*PI)
#define UNIT_SPHERE_AREA_OVER_SIX ((4.0f*PI)/6.0f)
#define ONE_OVER_PI (1.0f/PI)
#define ONE_OVER_TWO_PI (1.0f/TAU)

#define TET_MAX (0.577350259f)
#define TET_MIN (0.288675159f)

#define COLOR_COMPONENT_TO_FLOAT 0.00392156862f
#define FLOAT_TO_COLOR_COMPONENT 255.999f
#define DEG_TO_RAD 0.0174533f

#define MAX_COLOR_VALUE 0xFF

#define MATERIAL_IS_REFLECTIVE ((u8)1)
#define MATERIAL_IS_REFRACTIVE ((u8)2)
#define MATERIAL_IS_EMISSIVE ((u8)4)
#define MATERIAL_HAS_ALBEDO_MAP ((u8)16)
#define MATERIAL_HAS_NORMAL_MAP ((u8)32)
#define MATERIAL_HAS_MEDIUM ((u8)64)

#define GEOMETRY_IS_VISIBLE ((u8)1)
#define GEOMETRY_IS_SHADOWING ((u8)2)
#define GEOMETRY_IS_TRANSPARENT ((u8)4)

#define TRACE_OFFSET 0.0001f

#define MAX_HIT_DEPTH 4
#define MAX_DISTANCE INFINITY
#define MAX_TRIANGLES_PER_MESH_BVH_NODE 2
#define MAX_OBJS_PER_SCENE_BVH_NODE 2
#define MAX_PRIMITIVES_PER_LEAF ( \
            MAX_TRIANGLES_PER_MESH_BVH_NODE > MAX_OBJS_PER_SCENE_BVH_NODE ? \
            MAX_TRIANGLES_PER_MESH_BVH_NODE : MAX_OBJS_PER_SCENE_BVH_NODE   \
)

#define IOR_AIR 1.0003f
#define IOR_GLASS 1.52f

#define Kilobytes(value) ((value)*1024LL)
#define Megabytes(value) (Kilobytes(value)*1024LL)
#define Gigabytes(value) (Megabytes(value)*1024LL)
#define Terabytes(value) (Gigabytes(value)*1024LL)

#define MEMORY_SIZE Gigabytes(1)
#define MEMORY_BASE Terabytes(2)

#define MAX_WIDTH 3840
#define MAX_HEIGHT 2160
#define MAX_WINDOW_SIZE (MAX_WIDTH * MAX_HEIGHT)

#define DEFAULT_WIDTH 480
#define DEFAULT_HEIGHT 360

#define WINDOW_CONTENT_PIXEL_SIZE 4
#define WINDOW_CONTENT_SIZE (MAX_WINDOW_SIZE * WINDOW_CONTENT_PIXEL_SIZE)

#define BOX__ALL_SIDES (BoxSide_Top | BoxSide_Bottom | BoxSide_Left | BoxSide_Right | BoxSide_Front | BoxSide_Back)
#define BOX__VERTEX_COUNT 8
#define BOX__EDGE_COUNT 12
#define GRID__MAX_SEGMENTS 101

#define TET__VERTEX_COUNT 4
#define TET__EDGE_COUNT 6
#define QUAD__VERTEX_COUNT 4
#define QUAD__EDGE_COUNT 4

#define CURVE_STEPS 360

#define CUBE_UV_COUNT 4
#define CUBE_NORMAL_COUNT 6
#define CUBE_VERTEX_COUNT 8
#define CUBE_TRIANGLE_COUNT 12

#define SCENE_HAD_EMISSIVE_QUADS 1

#define CAMERA_DEFAULT__FOCAL_LENGTH 2.0f
#define CAMERA_DEFAULT__TARGET_DISTANCE 10

#define NAVIGATION_DEFAULT__MAX_VELOCITY 5
#define NAVIGATION_DEFAULT__ACCELERATION 10
#define NAVIGATION_SPEED_DEFAULT__TURN   1
#define NAVIGATION_SPEED_DEFAULT__ORIENT 0.002f
#define NAVIGATION_SPEED_DEFAULT__ORBIT  0.002f
#define NAVIGATION_SPEED_DEFAULT__ZOOM   0.003f
#define NAVIGATION_SPEED_DEFAULT__DOLLY  1
#define NAVIGATION_SPEED_DEFAULT__PAN    0.03f

#define VIEWPORT_DEFAULT__NEAR_CLIPPING_PLANE_DISTANCE 0.001f
#define VIEWPORT_DEFAULT__FAR_CLIPPING_PLANE_DISTANCE 1000.0f

#define fractionOf(x) ((x) - floorf(x))
#define oneMinusFractionOf(x) (1 - fractionOf(x))