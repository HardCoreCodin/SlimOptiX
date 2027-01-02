#pragma once

#include "./ray_tracer_base.h"


INLINE_XPU Color sample(const Material &material, u8 slot, const Texture *textures, vec2 uv, f32 uv_coverage) {
    return (textures && material.texture_count > slot) ? textures[material.texture_ids[slot]].sample(uv.x, uv.y, uv_coverage).color : Black;
}

INLINE_XPU Color sample(const Texture &texture, const RayHit &hit) {
    return texture.sample(hit.uv.x, hit.uv.y, hit.uv_coverage).color;
}

INLINE_XPU Color sample(const Material &material, const RayHit &hit, u8 texture_slot, const Texture *textures) {
    return sample(material, texture_slot, textures, hit.uv, hit.uv_coverage);
}

INLINE_XPU Color sampleAlbedo(const Material &material, const RayHit &hit, const Texture *textures) {
    return sample(material, hit, 0, textures);
}

INLINE_XPU Color sampleNormal(const Material &material, const RayHit &hit, const Texture *textures) {
    return sample(material, hit, 1, textures);
}

INLINE_XPU vec3 sampleNormal(const Material &material, const RayHit &hit, const Texture *textures, const vec3 &normal) {
    return rotateNormal(normal, sampleNormal(material, hit, textures), material.normal_magnitude);
}

INLINE_XPU Color sampleSkyboxColor(const vec3& dir, const RayTracerSettings& settings, const Texture* textures) {
    return settings.render_mode == RenderMode_Beauty &&
           settings.skybox_color_texture_id >= 0 ?
        textures[settings.skybox_color_texture_id].sampleCube(dir.x, dir.y, dir.z).color : Black;
}

INLINE_XPU Color sampleSkyboxRadiance(const vec3& dir, const RayTracerSettings& settings, const Texture* textures) {
    return settings.render_mode == RenderMode_Beauty &&
           settings.skybox_radiance_texture_id >= 0 ?
        textures[settings.skybox_radiance_texture_id].sampleCube(dir.x, dir.y, dir.z).color : Black;
}

INLINE_XPU Color sampleSkyboxIrradiance(const vec3& dir, const RayTracerSettings& settings, const Texture* textures) {
    return settings.render_mode == RenderMode_Beauty &&
           settings.skybox_irradiance_texture_id >= 0 ?
        textures[settings.skybox_irradiance_texture_id].sampleCube(dir.x, dir.y, dir.z).color : Black;
}


struct SurfaceShader {
    Color F, albedo_from_map, Fs, Fd;
    vec3 P, N, V, L, R, RF, H, prior_P, emissive_quad_vertices[4];
    f32 Ld, Ld2, NdotL, NdotV, NdotH, HdotL, IOR;
    bool refracted = false;

    INLINE_XPU void shadeFromIBL(const Material &material, const RayTracerSettings& settings, const Texture* textures, Color& color, const Color factor = White) {
        if (settings.skybox_irradiance_texture_id < 0 ||
            settings.skybox_radiance_texture_id < 0)
            return;

        L = N;
        NdotL = 1.0f;
        Color D{sampleSkyboxRadiance(N, settings, textures)};
        Color S{sampleSkyboxIrradiance(R, settings, textures)};
        radianceFraction(material);
        color = D.mulAdd(Fd * factor, Fs.mulAdd(S * factor, color));
    }

    INLINE_XPU void prepareForShading(const Material& material, RayHit &hit, const vec3& ray_direction, const Texture *textures) {
        P = hit.position;
        N = hit.from_behind ? -hit.Ng : hit.Ng;

        if (textures && material.hasNormalMap())
            N = rotateNormal(N, sampleNormal(material, hit, textures), material.normal_magnitude);

        R = RF = ray_direction.reflectedAround(N);
        V = -ray_direction;
        NdotV = clampedValue(N.dot(V));
        albedo_from_map = (textures && material.hasAlbedoMap()) ? sampleAlbedo(material, hit, textures) : White;

        refracted = material.isRefractive() || material.hasMedium();
        if (refracted) {
            IOR = material.IOR == 1.0f ? 1.0f : (hit.from_behind ? (material.IOR / IOR_AIR) : (IOR_AIR / material.IOR));
            f32 c = IOR*IOR * (1.0f - (NdotV * NdotV));
            refracted = c < 1.0f;
            if (refracted)
                RF = IOR == 1.0f ? ray_direction : (N.scaleAdd(IOR * NdotV - sqrtf(1 - c), ray_direction * IOR).normalized());
        }
    }

    INLINE_XPU void radianceFraction(const Material& material) {
        Fs = Black;
        Fd = material.albedo * albedo_from_map;
        if (material.brdf == BRDF_CookTorrance) {
            Fd *= (1.0f - material.metalness) * ONE_OVER_PI;

            if (NdotV > 0.0f) { // TODO: This should not be necessary to check for, because rays would miss in that scenario so the code should never even get to this point - and yet it seems like it does.
                // If the viewing direction is perpendicular to the normal, no light can reflect
                // Both the numerator and denominator would evaluate to 0 in this case, resulting in NaN

                // If roughness is 0 then the NDF (and hence the entire brdf) evaluates to 0
                // Otherwise, a negative roughness makes no sense logically and would be a user-error
                if (material.roughness > 0.0f) {
                    H = (L + V).normalized();
                    NdotH = clampedValue(N.dot(H));
                    HdotL = clampedValue(H.dot(L));
                    Fs = cookTorrance(material.roughness, NdotL, NdotV, HdotL, NdotH, material.reflectivity, F);
                    Fd *= 1.0f - F;
                }
            }
        } else {
            Fd *= material.roughness * ONE_OVER_PI;

            if (material.brdf != BRDF_Lambert) {
                f32 specular_factor, exponent;
                if (material.brdf == BRDF_Phong) {
                    exponent = 4.0f;
                    specular_factor = clampedValue(R.dot(L));
                } else {
                    exponent = 16.0f;
                    specular_factor = clampedValue(N.dot((L + V).normalized()));;
                }
                if (specular_factor > 0.0f)
                    Fs = material.reflectivity * (powf(specular_factor, exponent) * (1.0f - material.roughness));
            }
        }
    }

    INLINE_XPU bool isFacingLight(const Light &light) {
        if (light.flags & Light_IsDirectional) {
            Ld = INFINITY;
            Ld2 = 1.0f;
            L = -light.transform.position;
        } else {
            L = light.transform.position - P;
            Ld2 = L.squaredLength();
            Ld = sqrtf(Ld2);
            L /= Ld;
        }
        NdotL = clampedValue(L.dot(N));
        return NdotL > 0.0f;
    }

    INLINE_XPU vec3 getAreaLightVector(const Transform &transform) {
        const f32 sx = transform.scale.x;
        const f32 sz = transform.scale.z;
        if (sx == 0 || sz == 0)
            return 0.0f;

        vec3 U{transform.orientation * vec3{sx < 0 ? -sx : sx, 0.0f, 0.0f}};
        vec3 V{transform.orientation * vec3{0.0f, 0.0f , sz < 0 ? -sz : sz}};
        emissive_quad_vertices[0] = transform.position - U - V;
        emissive_quad_vertices[1] = transform.position + U - V;
        emissive_quad_vertices[2] = transform.position + U + V;
        emissive_quad_vertices[3] = transform.position - U + V;

        vec3 u1n{(emissive_quad_vertices[0] - P).normalized()};
        vec3 u2n{(emissive_quad_vertices[1] - P).normalized()};
        vec3 u3n{(emissive_quad_vertices[2] - P).normalized()};
        vec3 u4n{(emissive_quad_vertices[3] - P).normalized()};

        return {
            u1n.cross(u2n) * (acosf(u1n.dot(u2n)) * 0.5f) +
            u2n.cross(u3n) * (acosf(u2n.dot(u3n)) * 0.5f) +
            u3n.cross(u4n) * (acosf(u3n.dot(u4n)) * 0.5f) +
            u4n.cross(u1n) * (acosf(u4n.dot(u1n)) * 0.5f)
        };
    }

    INLINE_XPU bool shadeFromEmissiveQuads(const Material& material, Ray& ray, RayHit& hit, const Geometry *geometry, const Geometry* geometries, u32 geometry_count, const Material* materials, Color &color) {
        bool found = false;

        vec3 Ro;
        f32 Ld_rcp, sphere_squared_distance_To_center;

        const Transform *xform;
        const Geometry *shadowing_geo, *emissive_quad = geometries;
        for (u32 i = 0; i < geometry_count; i++, emissive_quad++) {
            if (emissive_quad == geometry ||
                emissive_quad->type != GeometryType_Quad ||
                !(materials[emissive_quad->material_id].isEmissive()))
                continue;

            xform = &emissive_quad->transform;
            L = emissive_quad->transform.position - P;
            NdotL = N.dot(L);
            if (NdotL <= 0.0f)// || L.dot(xform->orientation * vec3{0.0f, -1.0f, 1.0f}) <= 0.0f)
                continue;

            Ld2 = L.squaredLength();
            Ld = sqrt(Ld2);
            Ld_rcp = 1.0f / Ld;
            L *= Ld_rcp;
            NdotL *= Ld_rcp;
            Ro = L.scaleAdd(TRACE_OFFSET, P);
            ray.localize(Ro, L, *xform);
            hit.distance = INFINITY;
            ray.direction = ray.direction.normalized();
            if (ray.hitsDefaultQuad(hit, emissive_quad->flags & GEOMETRY_IS_TRANSPARENT))
                found = true;

            f32 emission_intensity = N.dot(getAreaLightVector(*xform));
            if (emission_intensity > 0) {
                bool skip = true;
                for (const vec3 &vertex : emissive_quad_vertices) {
                    if (N.dot(vertex - P) >= 0) {
                        skip = false;
                        break;
                    }
                }
                if (skip)
                    continue;

                f32 shaded_light = 1.0f;
                shadowing_geo = geometries;
                for (u32 s = 0; s < geometry_count; s++, shadowing_geo++) {
                    if (shadowing_geo == emissive_quad||
                        shadowing_geo == geometry)
                        continue;

                    ray.localize(Ro, L, shadowing_geo->transform);
                    hit.distance = INFINITY;
                    ray.direction = ray.direction.normalized();
                    f32 d = 1.0f;
                    if (shadowing_geo->type == GeometryType_Sphere) {
                        if (ray.hitsDefaultSphere(hit, shadowing_geo->flags & GEOMETRY_IS_TRANSPARENT, &sphere_squared_distance_To_center)) {
                            d -= (1.0f - sqrtf(sphere_squared_distance_To_center)) /
                                 (hit.distance * emission_intensity * 3.0f);
                        }
                    } else if (shadowing_geo->type == GeometryType_Quad) {
                        if (ray.hitsDefaultQuad(hit, shadowing_geo->flags & GEOMETRY_IS_TRANSPARENT))
                            d -= 3.0f * (1.0f - Max(abs(hit.position.x), abs(hit.position.z))) /
                                (hit.distance * emission_intensity);
                    }
                    shaded_light = Min(shaded_light, d);
                }

                if (shaded_light > 0.0f) {
                    radianceFraction(material);
                    color = (Fd + Fs).mulAdd(materials[emissive_quad->material_id].emission * (emission_intensity * shaded_light * 7.0f), color);
                }
            }
        }

        return found;
    }

    INLINE_XPU void shadeFromLight(const Material& material, const Light &light, Color &color) {
        radianceFraction(material);
        color = (Fs + Fd).mulAdd(light.color * (NdotL * light.intensity / Ld2), color);
    }

    INLINE_XPU void shadeFromLights(RayTracerBase& ray_tracer, const Material& material, Color &color) {
        for (u32 i = 0; i < ray_tracer.counts.lights; i++) {
            const Light& light{ray_tracer.lights[i]};
            if (isFacingLight(light)) {
                bool in_shadow = false;
                if (light.flags & Light_IsShadowing) {
                    ray_tracer.shadow_ray.origin = P;
                    ray_tracer.shadow_ray.direction = L;
                    ray_tracer.trace(ray_tracer.shadow_ray, ray_tracer.shadow_hit, Ld, true);
                    in_shadow = ray_tracer.shadow_hit.found;
                }
                if (!in_shadow)
                    shadeFromLight(material, light, color);
            }
        }
    }

    INLINE_XPU void shadeFromMedium(RayTracerBase& ray_tracer, const Material& material, Color& transparency, Color &color) {
        const Color sigma_a = material.absorption;// * 100.0f; // absorption coefficient
        const f32 d = (prior_P - P).length();
        f32 step_size = ray_tracer.primary_hit.cone_width ;// * 100.0f;
        const u32 ns = clampedValue((u32)ceilf(d / step_size), 15.0f, 100.0f);
        step_size = d / (f32)ns;
        vec3 sample_pos{prior_P};
        vec3 step = ray_tracer.primary_ray.direction * step_size;
        sample_pos += step * 0.5f;
        for (u32 n = 0; n < ns; ++n, sample_pos += step) {
            // attenuate volume object transparency by current sample transmission value
            transparency *= sigma_a.exp(-step_size);

            // In-Scattering. Find the distance traveled by light through
            // the volume to our sample point. Then apply Beer's law.
            if (ray_tracer.lights && ray_tracer.counts.lights > 0) {
                for (u32 i = 0; i < ray_tracer.counts.lights; i++) {
                    const Light& light{ray_tracer.lights[i]};
                    Ld2 = (light.transform.position - sample_pos).squaredLength();
                    Ld = sqrtf(Ld2);
                    color += transparency * sigma_a.exp(-Ld) * light.color * (0.01f * light.intensity / Ld2);
                }
            }
        }
    }

    INLINE_XPU void shade(RayTracerBase &ray_tracer, Geometry* geometry, const Material& material, Color& color) {
        Ray& ray{ray_tracer.primary_ray};
        RayHit& hit{ray_tracer.primary_hit};

        Color transparency{White}; // initialize transparency to 1
        prior_P = ray.depth == 1 ? ray.origin : P;
        prepareForShading(material, hit, ray.direction, ray_tracer.textures);
        if (material.hasMedium()) {
            if (hit.from_behind)
                shadeFromMedium(ray_tracer, material, transparency, color);
        } else {
            // Point / Directional lights:
            if (ray_tracer.lights && ray_tracer.counts.lights > 0)
                shadeFromLights(ray_tracer, material, color);

            // Area Lights:
            if (ray_tracer.scene_flags & SCENE_HAD_EMISSIVE_QUADS)
                shadeFromEmissiveQuads(material, ray_tracer.shadow_ray, ray_tracer.shadow_hit, geometry,
                ray_tracer.geometries, ray_tracer.counts.geometries, ray_tracer.materials, color);

            // Image Based Lighting:
            shadeFromIBL(material, ray_tracer.settings, ray_tracer.textures, color, transparency);
        }
    }

    INLINE_XPU Color shadePixelDebug(
        RayHit &hit,
        const Material &material,
        const RayTracerSettings &settings,
        const CameraRayProjection &projection,
        const Texture *textures) {
        const f32 depth = projection.getDepthAt(P);
        switch (settings.render_mode) {
            case RenderMode_UVs      : return getColorByUV(hit.uv);
            case RenderMode_Depth    : return getColorByDistance(hit.distance);
            case RenderMode_CameraPos: return fractionColor(projection.getInCameraSpace(P));
            case RenderMode_Positions: return positionColor(P);
            case RenderMode_Normals  : return directionToColor(N);
            case RenderMode_NormalMap: return sampleNormal(material, hit, textures);
            case RenderMode_MipLevel : return textures ? settings.mip_level_colors[textures[0].mipLevel(hit.uv_coverage)] : Grey;
            case RenderMode_Albedo   : return albedo_from_map;
            default: break;
        }
        return Black;
    }
};