#pragma once

#include "./surface_shader.h"

struct RayTracer : RayTracerBase {
    SurfaceShader surface;

    INLINE_XPU void renderPixel(
        const vec3                & initial_direction,
        Color                     & color,
        f32                       & depth
    ) {
    #ifdef NON_OPTIX
        scene_tracer.aux_ray.depth = 1;
    #endif

        color = Black;
        depth = INFINITY;
        Geometry *geometry = nullptr;
        Ray& ray{primary_ray};
        RayHit& hit{primary_hit};
        ray.depth = 1;
        const f32 one_over_distance_to_pixel_center = 1.0f / initial_direction.length();
        ray.reset(projection.camera_position, initial_direction * one_over_distance_to_pixel_center);
        if (settings.render_mode == RenderMode_Beauty) {
            Color next_throughput, throughput = 1.0f;
            u32 depth_left = settings.max_depth;

            LightTracer light_tracer{};
            surface.prior_P = {0.0f};

            while (depth_left) {
                Color current_color = Black;
                geometry = trace(ray, hit);
                if (hit.found) {
                    const Material& material{materials[geometry->material_id]};
                    if (material.isEmissive() && geometry->type == GeometryType_Quad && !hit.from_behind) {
                        depth_left = 0;
                        current_color = material.emission;
                    } else {
                        hit.position = ray[hit.distance];
                        hit.finalize(geometry->transform.scale, material.uv_repeat, one_over_distance_to_pixel_center);

                        surface.shade(*this, geometry, material, current_color);

                        // if (depth_left == settings.max_depth) depth = projection.getDepthAt(surface.P);

                        if ((material.isReflective() ||
                             material.isRefractive() ||
                             material.hasMedium()) &&
                            --depth_left) {
                            ray.depth++;
                            if (surface.IOR == 1.0f) {
                                next_throughput = 1.0f;
                            } else {
                                surface.F = schlickFresnel(clampedValue(surface.N.dot(surface.R)), material.reflectivity);
                                next_throughput = surface.refracted ? (1.0f - surface.F) : surface.F;
                            }
                            ray.origin = surface.P;
                            ray.direction = surface.RF;
    #ifdef NON_OPTIX
                            scene_tracer.aux_ray.depth++;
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
            geometry = trace(ray, hit);
            if (hit.found) {
                const Material& material{materials[geometry->material_id]};
                hit.position = ray[hit.distance];
                hit.finalize(geometry->transform.scale, material.uv_repeat, one_over_distance_to_pixel_center);
                surface.prepareForShading(material, hit, ray.direction, textures);
                color = surface.shadePixelDebug(hit, material, settings, projection, textures);
            }
        }
    }
};