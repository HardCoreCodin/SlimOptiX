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
    RayHit shadow_hit;
    Ray shadow_ray;

    while (depth_left) {
        current_color = Black;

        const Geometry *geometry = scene_tracer.trace(ray, hit, scene);
        if (geometry) { // Hit:
            const Material& material{scene.materials[geometry->material_id]};
            if (material.isEmissive() && geometry->type == GeometryType_Quad && !hit.from_behind) {
                depth_left = 0;
                current_color = material.emission;
            } else {
                hit.finalize(geometry->transform.scale, material.uv_repeat, projection.getProjectedArea(ray.pixel_coords));
                surface.prepareForShading(material, ray, hit, scene.textures);
                if (depth_left == settings.max_depth) depth = projection.getDepthAt(surface.P);

                // Point / Directional lights:
                if (scene.lights && scene.counts.lights > 0) {
                    for (u32 i = 0; i < scene.counts.lights; i++) {
                        const Light& light{scene.lights[i]};
                        if (surface.isFacingLight(light)) {
                            bool in_shadow = false;
                            if (light.flags & Light_IsShadowing) {
                                shadow_ray.origin = surface.P;
                                shadow_ray.direction = surface.L;
                                in_shadow = scene_tracer.trace(shadow_ray, shadow_hit, scene, true, surface.Ld);
                            }
                            if (!in_shadow)
                                surface.shadeFromLight(material, light, current_color);
                        }
                    }
                }

                // Area Lights:
                if (scene.flags & SCENE_HAD_EMISSIVE_QUADS)
                    surface.shadeFromEmissiveQuads(material, shadow_ray, shadow_hit, geometry, scene.geometries, scene.counts.geometries, scene.materials, current_color);

                // Image Based Lighting:
                surface.shadeFromIBL(material, settings, scene.textures, current_color);

                if ((material.isReflective() ||
                     material.isRefractive()) &&
                    --depth_left) {
                    ray.depth++;
                    scene_tracer.aux_ray.depth++;
                    surface.F = schlickFresnel(clampedValue(surface.N.dot(surface.R)), material.reflectivity);
                    next_throughput = surface.refracted ? (1.0f - surface.F) : surface.F;
                    ray.reset(surface.P, surface.RF);
                } else depth_left = 0;
            }
        } else { // Miss:
            depth_left = 0;
            if (settings.skybox_color_texture_id >= 0)
                current_color = sampleSkyboxColor(ray.direction, settings, scene.textures);
        }

        if (scene.lights)
            for (u32 i = 0; i < scene.counts.lights; i++)
                if (light_tracer.hitLight(scene.lights[i], ray, shadow_ray, hit.distance))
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

    const Geometry* geometry = scene_tracer.trace(ray, hit, scene);
    if (geometry) { // Hit:
        const Material& material{scene.materials[geometry->material_id]};
        color = surface.shadePixelDebug(ray, hit, *geometry, material, settings, projection, scene.textures);
    }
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