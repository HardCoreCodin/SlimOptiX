#pragma once

#include "./surface_shader.h"


INLINE_XPU void renderPixel(
    const RayTracerSettings   & settings,
    const CameraRayProjection & projection,
#ifdef NON_OPTIX
    Scene                     & scene,
    SceneTracer               & scene_tracer,
#else
    SceneCountsData           & counts,
    Geometry                  * geometries,
    Material                  * materials,
    Texture                   * textures,
    Light                     * lights,
    OptixTraversableHandle    & world,
    const u8                    scene_flags,
#endif
    SurfaceShader             & surface,
    Ray                       & ray,
    RayHit                    & hit,
    const vec3                & direction,
    Color                     & color,
    f32                       & depth
) {
#ifdef NON_OPTIX
    SceneCountsData & counts{scene.counts};
    Geometry * geometries = scene.geometries;
    Material * materials = scene.materials;
    Texture  * textures = scene.textures;
    Light    * lights = scene.lights;
    u8 scene_flags = scene.flags;
    scene_tracer.aux_ray.depth = 1;
#endif

    color = Black;
    depth = INFINITY;
    Geometry *geometry = nullptr;

    ray.depth = 1;
    ray.reset(projection.camera_position, direction.normalized());
#ifndef NON_OPTIX
    owl::Ray owlRay((owl::vec3f)ray.origin, (owl::vec3f)ray.direction, 0,CUDART_INF);
#endif
    if (settings.render_mode == RenderMode_Beauty) {
        Color current_color, next_throughput, throughput = 1.0f;
        u32 depth_left = settings.max_depth;

        LightTracer light_tracer{};
        RayHit shadow_hit;
        Ray shadow_ray;
        vec3 prior_P{0.0f};

        while (depth_left) {
            current_color = Black;

#ifdef NON_OPTIX
            scene_tracer.trace(ray, hit, scene, geometry);
#else
            hit.found = false;
            hit.distance = CUDART_INF;
            owl::traceRay(world, owlRay, hit);
            geometry = hit.found ? &geometries[hit.id] : nullptr;
#endif
            if (hit.found) {
                const Material& material{materials[geometry->material_id]};
                if (material.isEmissive() && geometry->type == GeometryType_Quad && !hit.from_behind) {
                    depth_left = 0;
                    current_color = material.emission;
                } else {
                    Color transparency{White}; // initialize transparency to 1
                    hit.finalize(geometry->transform.scale, material.uv_repeat, projection.getProjectedArea(ray.pixel_coords));
                    prior_P = ray.depth == 1 ? ray.origin : surface.P;
                    surface.prepareForShading(material, ray, hit, textures);
                    if (hit.from_behind && material.hasMedium()) {
                        const Color sigma_a = Color{BrightCyan} * 100.0f; // absorption coefficient
                        const f32 d = (prior_P - surface.P).length();
                        f32 step_size = 0.02f;
                        const u32 ns = (u32)ceilf(d / step_size);
                        step_size = d / (f32)ns;
                        vec3 sample_pos{prior_P};
                        vec3 step = ray.direction * step_size;
                        sample_pos += step * 0.5f;
                        for (u32 n = 0; n < ns; ++n, sample_pos += step) {
                            // attenuate volume object transparency by current sample transmission value
                            transparency *= sigma_a.exp(-step_size);

                            // In-Scattering. Find the distance traveled by light through
                            // the volume to our sample point. Then apply Beer's law.
                            if (lights && counts.lights > 0) {
                                for (u32 i = 0; i < counts.lights; i++) {
                                    const Light& light{lights[i]};
                                    surface.Ld2 = (light.transform.position - sample_pos).squaredLength();
                                    surface.Ld = sqrtf(surface.Ld2);
                                    current_color += transparency * sigma_a.exp(-surface.Ld) * light.color * (0.1f * light.intensity / surface.Ld2);
                                }
                            }
                        }
                    } else if (!material.hasMedium()) {
                        // if (depth_left == settings.max_depth) depth = projection.getDepthAt(surface.P);

                        // Point / Directional lights:
                        if (lights && counts.lights > 0) {
                            for (u32 i = 0; i < counts.lights; i++) {
                                const Light& light{lights[i]};
                                if (surface.isFacingLight(light)) {
                                    bool in_shadow = false;
                                    if (light.flags & Light_IsShadowing) {
                                        shadow_ray.origin = surface.P;
                                        shadow_ray.direction = surface.L;
#ifdef NON_OPTIX
                                        Geometry* light_geometry = nullptr;
                                        scene_tracer.trace(shadow_ray, shadow_hit, scene, light_geometry, true, surface.Ld);
#else
                                        shadow_hit.found = false;
                                        owlRay = owl::Ray((owl::vec3f)shadow_ray.origin, (owl::vec3f)shadow_ray.direction, TRACE_OFFSET,surface.Ld);
                                        owl::traceRay(world, owlRay, shadow_hit);
#endif
                                        in_shadow = shadow_hit.found;
                                    }
                                    if (!in_shadow)
                                        surface.shadeFromLight(material, light, current_color);
                                }
                            }
                        }

                        // Area Lights:
                        if (scene_flags & SCENE_HAD_EMISSIVE_QUADS)
                            surface.shadeFromEmissiveQuads(material, shadow_ray, shadow_hit, geometry, geometries, counts.geometries, materials, current_color);
                    }
                    // Image Based Lighting:
                    surface.shadeFromIBL(material, settings, textures, current_color, transparency);

                    if ((material.isReflective() ||
                         material.isRefractive() || (material.hasMedium() && ray.depth == 1)) &&
                        --depth_left) {
                        ray.depth++;
                        surface.F = schlickFresnel(clampedValue(surface.N.dot(surface.R)), material.reflectivity);
                        next_throughput = surface.refracted ? (1.0f - surface.F) : surface.F;
                        ray.reset(surface.P, surface.RF);
#ifdef NON_OPTIX
                        scene_tracer.aux_ray.depth++;
#else
                        owlRay = owl::Ray((owl::vec3f)surface.RF.scaleAdd(TRACE_OFFSET, surface.P), (owl::vec3f)ray.direction, TRACE_OFFSET,CUDART_INF);
#endif

                    } else depth_left = 0;
                }
            } else { // Miss:
                depth_left = 0;
                if (settings.skybox_color_texture_id >= 0)
                    current_color = sampleSkyboxColor(ray.direction, settings, textures);
            }

            if (lights)
                for (u32 i = 0; i < counts.lights; i++)
                    if (light_tracer.hitLight(lights[i], ray, shadow_ray, hit.distance))
                        current_color = lights[i].color.scaleAdd(pow(light_tracer.integrateDensity(), 8.0f) * 4, current_color);

            color = current_color.mulAdd(throughput, color);
            throughput *= next_throughput;
        }

        color.applyToneMapping();
    } else {
#ifdef NON_OPTIX
        scene_tracer.trace(ray, hit, scene, geometry);
#else
        hit.found = false;
        owl::traceRay(world, owlRay, hit);
        geometry = hit.found ? &geometries[hit.id] : nullptr;
#endif
        if (hit.found) {
            const Material& material{materials[geometry->material_id]};
            color = surface.shadePixelDebug(ray, hit, *geometry, material, settings, projection, textures);
        }
    }
}