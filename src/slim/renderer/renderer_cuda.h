#pragma once

#include "./ray_tracer.h"
#include "./surface_shader.h"

#define MESH_BVH_STACK_SIZE 16
#define SCENE_BVH_STACK_SIZE 6

__device__ void d_render(
    const SceneData&           scene,
    const RayTracerSettings&   settings,
    const CameraRayProjection& projection,
    const Dimensions&          dim,
    u32* content,
    i32 x,
    i32 y) {
    // compute rgba values for a simple test pattern
    // uint32_t r = x & 0xff;
    // uint32_t g = y & 0xff;
    // uint32_t b = (x + y) & 0xff;
    // uint32_t a = 0xff;
    //
    // render_data.content[render_data.dim.width * y + x]
    //   = (r << 0)
    //   | (g << 8)
    //   | (b << 16)
    //   | (a << 24);

    u32 scene_stack[SCENE_BVH_STACK_SIZE], mesh_stack[MESH_BVH_STACK_SIZE];
    SceneTracer scene_tracer{scene_stack, mesh_stack};
    SurfaceShader surface;
    RayHit hit;
    Color color;
    f32 depth;
    Ray ray;
    ray.pixel_coords.x = x;
    ray.pixel_coords.y = y;

    hit.scaling_factor = 1.0f / sqrtf(projection.squared_distance_to_projection_plane +
        vec2{x, -y}.scaleAdd(projection.sample_size, projection.C_start).squaredLength());

    renderPixel(settings, projection, *((Scene*)(&scene)), scene_tracer, surface, ray, hit,
                projection.getRayDirectionAt(x, y), color, depth);

    content[dim.width * y + x] = color.toByteColor().value;
}