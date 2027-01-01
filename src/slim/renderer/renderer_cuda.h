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

    u32 scene_stack[SCENE_BVH_STACK_SIZE], mesh_stack[MESH_BVH_STACK_SIZE];
    SceneTracer scene_tracer{scene_stack, mesh_stack};
    SurfaceShader surface;
    RayHit hit;
    Color color;
    f32 depth;
    Ray ray;
    ray.pixel_coords.x = x;
    ray.pixel_coords.y = y;

    renderPixel(settings, projection, *((Scene*)(&scene)), scene_tracer, surface, ray, hit,
                projection.getRayDirectionAt(x, y), color, depth);

    content[dim.width * y + x] = color.toByteColor().value;
}