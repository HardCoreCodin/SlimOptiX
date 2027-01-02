#pragma once

#include "./ray_tracer.h"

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

    Color color;
    f32 depth;

    RayTracer ray_tracer{
        settings,
        projection,
        scene.counts,
        scene.flags,
        scene.geometries,
        scene.materials,
        scene.textures,
        scene.lights,
        *((Scene*)(&scene)),
        scene_tracer
    };

    ray_tracer.primary_ray.pixel_coords.x = x;
    ray_tracer.primary_ray.pixel_coords.y = y;
    ray_tracer.renderPixel(projection.getRayDirectionAt(x, y), color, depth);

    content[dim.width * y + x] = color.toByteColor().value;
}