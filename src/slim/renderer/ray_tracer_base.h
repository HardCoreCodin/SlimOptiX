#pragma once

#include "../core/ray.h"
#include "../scene/light.h"
#include "../scene/camera.h"
#include "../scene/material.h"
#include "../core/texture.h"


struct RayTracerBase {
    const RayTracerSettings   & settings;
    const CameraRayProjection & projection;
    const SceneCountsData     & counts;
    const u16                   scene_flags;
    Geometry                  * geometries;
    Material                  * materials;
    Texture                   * textures;
    Light                     * lights;
#ifdef NON_OPTIX
    Scene& scene;
    SceneTracer& scene_tracer;
#else
    OptixTraversableHandle & world;
    owl::Ray owlRay;
#endif

    RayHit primary_hit, shadow_hit;
    Ray primary_ray, shadow_ray;

    INLINE_XPU Geometry* trace(Ray &ray, RayHit& hit, const f32 max_distance = INFINITY, const bool any_hit = false) {
        hit.found = false;
#ifdef NON_OPTIX
        return scene_tracer.trace(ray, hit, scene, any_hit, max_distance);
#else
        hit.distance = max_distance;
        ray.origin = ray.direction.scaleAdd(TRACE_OFFSET, ray.origin);
        owlRay = {(owl::vec3f)ray.origin, (owl::vec3f)ray.direction, 0.0f,max_distance};
        owl::traceRay(world, owlRay, hit);
        return hit.found ? &geometries[hit.id] : nullptr;
#endif
    }
};