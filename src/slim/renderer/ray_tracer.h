#pragma once

#include "./surface_shader.h"


INLINE_XPU void renderPixelBeauty(
    const RayTracerSettings &settings,
    const CameraRayProjection &projection,
    Scene &scene,
    SceneTracer &scene_tracer,
    SurfaceShader &surface,
    Ray &ray,
    RayHit &hit,

    const vec3 &direction,

    Color &color,
    f32 &depth
) {
    color = Black;
    depth = INFINITY;

    ray.reset(projection.camera_position, direction.normalized());

    Color current_color, next_throughput, throughput = 1.0f;
    u32 depth_left = settings.max_depth;
    ray.depth = scene_tracer.aux_ray.depth = 1;

    LightTracer light_tracer{};

    while (depth_left) {
        current_color = Black;

        surface.geometry = scene_tracer.trace(ray, hit, scene);
        if (surface.geometry) { // Hit:
            surface.material = scene.materials + surface.geometry->material_id;
            if (surface.material->isEmissive() && surface.geometry->type == GeometryType_Quad && !hit.from_behind) {
                depth_left = 0;
                current_color = surface.material->emission;
            } else {
                surface.prepareForShading(ray, hit, projection, scene.materials, scene.textures);
                if (depth_left == settings.max_depth) depth = projection.getDepthAt(hit.position);

                // Point / Directional lights:
                if (scene.lights && scene.counts.lights > 0) {
                    for (u32 i = 0; i < scene.counts.lights; i++) {
                        const Light& light{scene.lights[i]};
                        if (surface.isFacingLight(light)) {
                            bool in_shadow = false;
                            if (light.flags & Light_IsShadowing) {
                                surface.shadow_ray.origin = surface.P;
                                surface.shadow_ray.direction = surface.L;
                                in_shadow = scene_tracer.trace(surface.shadow_ray, surface.shadow_hit, scene, true, surface.Ld);
                            }
                            if (!in_shadow)
                                surface.shadeFromLight(light, current_color);
                        }
                    }
                }

                // Area Lights:
                if (scene.flags & SCENE_HAD_EMISSIVE_QUADS)
                    surface.shadeFromEmissiveQuads(scene.geometries, scene.counts.geometries, scene.materials, current_color);

                // Image Based Lighting:
                surface.shadeFromIBL(settings, scene.textures, current_color);

                if ((surface.material->isReflective() ||
                     surface.material->isRefractive()) &&
                    --depth_left) {
                    ray.depth++;
                    scene_tracer.aux_ray.depth++;
                    surface.F = schlickFresnel(clampedValue(surface.N.dot(surface.R)), surface.material->reflectivity);
                    next_throughput = surface.refracted ? (1.0f - surface.F) : surface.F;
                    ray.reset(hit.position, surface.RF);
                } else depth_left = 0;
            }
        } else { // Miss:
            depth_left = 0;
            if (settings.skybox_color_texture_id >= 0)
                current_color = sampleSkyboxColor(ray.direction, settings, scene.textures);
        }

        if (scene.lights)
            for (u32 i = 0; i < scene.counts.lights; i++)
                if (light_tracer.hitLight(scene.lights[i], ray, scene_tracer.aux_ray, hit.distance))
                    current_color = scene.lights[i].color.scaleAdd(pow(light_tracer.integrateDensity(), 8.0f) * 4, current_color);

        color = current_color.mulAdd(throughput, color);
        throughput *= next_throughput;
    }

    color.applyToneMapping();
}

INLINE_XPU void renderPixelDebugMode(
    const RayTracerSettings &settings,
    const CameraRayProjection &projection,
    Scene &scene,
    SceneTracer &scene_tracer,
    SurfaceShader &surface,
    Ray &ray,
    RayHit &hit,

    const vec3 &direction,

    Color &color,
    f32 &depth
) {
    color = Black;
    depth = INFINITY;

    ray.reset(projection.camera_position, direction.normalized());

    surface.geometry = scene_tracer.trace(ray, hit, scene);
    if (surface.geometry)
        color = surface.shadePixelDebug(ray, hit, settings, projection, scene.materials, scene.textures);
}

INLINE_XPU void renderPixel(
    const RayTracerSettings &settings,
    const CameraRayProjection &projection,
    Scene &scene,
    SceneTracer &scene_tracer,
    SurfaceShader &surface,
    Ray &ray,
    RayHit &hit,

    const vec3 &direction,

    Color &color,
    f32 &depth
) {
    if (settings.render_mode == RenderMode_Beauty)
        renderPixelBeauty(settings, projection, scene, scene_tracer, surface, ray, hit, direction, color, depth);
    else
        renderPixelDebugMode(settings, projection, scene, scene_tracer, surface, ray, hit, direction, color, depth);
}