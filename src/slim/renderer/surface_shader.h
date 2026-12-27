#pragma once

#include "../core/ray.h"
#include "../core/texture.h"
#include "../scene/material.h"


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
    const Geometry *geometry = nullptr;
    const Material *material = nullptr;
    Color F, albedo_from_map, Fs, Fd;
    Ray shadow_ray;
    RayHit shadow_hit;
    vec3 P, N, V, L, R, RF, H, emissive_quad_vertices[4];
    f32 Ld, Ld2, NdotL, NdotV, NdotH, HdotL, IOR;
    bool refracted = false;

    INLINE_XPU void shadeFromLight(const Light &light, Color &color) {
        radianceFraction();
        color = (Fs + Fd).mulAdd(light.color * (NdotL * light.intensity / Ld2), color);
    }

    INLINE_XPU void shadeFromIBL(const RayTracerSettings& settings, const Texture* textures, Color& color) {
        if (settings.skybox_irradiance_texture_id < 0 ||
            settings.skybox_radiance_texture_id < 0)
            return;

        L = N;
        NdotL = 1.0f;
        Color D{sampleSkyboxRadiance(N, settings, textures)};
        Color S{sampleSkyboxIrradiance(R, settings, textures)};
        radianceFraction();
        color = D.mulAdd(Fd, Fs.mulAdd(S, color));
    }

    INLINE_XPU void prepareForShading(Ray &ray, RayHit &hit, const CameraRayProjection& projection, const Material *materials, const Texture *textures) {
        // Finalize hit:
        const vec2 &uv_repeat{materials[geometry->material_id].uv_repeat};
        hit.uv *= uv_repeat;
        if (hit.from_behind) hit.normal = -hit.normal;

        // Compute uvs and uv-coverage using Ray Cones:
        // Note: This is done while the hit is still in LOCAL space and using its LOCAL and PRE-NORMALIZED ray direction
        hit.cone_width = hit.distance / (
            sqrtf(
                projection.squared_distance_to_projection_plane +
                    vec2{
                        ray.pixel_coords.x,
                        -ray.pixel_coords.y
                    }.scaleAdd(
                        projection.sample_size,
                        projection.C_start
                    ).squaredLength()
            )
        );
        hit.cone_width *= hit.cone_width;
        hit.cone_width *= hit.cone_width;
        hit.uv_coverage *= hit.cone_width / (
            uv_repeat.x *
            uv_repeat.y *
            hit.NdotRd *
            abs((1.0f - hit.normal).dot(geometry->transform.scale))
        );

        // Convert Ray Hit to world space, using the "t" value from the local-space ray_tracer:
        hit.position = ray[hit.distance];
        hit.normal = hit.Ng = geometry->transform.externDir(hit.normal); // Normalized


        material = materials + geometry->material_id;
        if (textures && material->hasNormalMap())
            hit.normal = rotateNormal(
                    hit.normal,
                    sampleNormal(*material, hit, textures),
                    material->normal_magnitude
        );

        P = hit.position;
        N = hit.normal;
        R = RF = ray.direction.reflectedAround(N);
        V = -ray.direction;
        NdotV = clampedValue(N.dot(V));
        albedo_from_map = (textures && material->hasAlbedoMap()) ? sampleAlbedo(*material, hit, textures) : White;

        refracted = material->isRefractive();
        if (refracted) {
            IOR = hit.from_behind ? (material->IOR / IOR_AIR) : (IOR_AIR / material->IOR);
            f32 c = IOR*IOR * (1.0f - (NdotV * NdotV));
            refracted = c < 1.0f;
            if (refracted)
                RF = N.scaleAdd(IOR * NdotV - sqrtf(1 - c), ray.direction * IOR).normalized();
        }
    }

    INLINE_XPU void radianceFraction() {
        Fs = Black;
        Fd = material->albedo * albedo_from_map;
        if (material->brdf == BRDF_CookTorrance) {
            Fd *= (1.0f - material->metalness) * ONE_OVER_PI;

            if (NdotV > 0.0f) { // TODO: This should not be necessary to check for, because rays would miss in that scenario so the code should never even get to this point - and yet it seems like it does.
                // If the viewing direction is perpendicular to the normal, no light can reflect
                // Both the numerator and denominator would evaluate to 0 in this case, resulting in NaN

                // If roughness is 0 then the NDF (and hence the entire brdf) evaluates to 0
                // Otherwise, a negative roughness makes no sense logically and would be a user-error
                if (material->roughness > 0.0f) {
                    H = (L + V).normalized();
                    NdotH = clampedValue(N.dot(H));
                    HdotL = clampedValue(H.dot(L));
                    Fs = cookTorrance(material->roughness, NdotL, NdotV, HdotL, NdotH, material->reflectivity, F);
                    Fd *= 1.0f - F;
                }
            }
        } else {
            Fd *= material->roughness * ONE_OVER_PI;

            if (material->brdf != BRDF_Lambert) {
                f32 specular_factor, exponent;
                if (material->brdf == BRDF_Phong) {
                    exponent = 4.0f;
                    specular_factor = clampedValue(R.dot(L));
                } else {
                    exponent = 16.0f;
                    specular_factor = clampedValue(N.dot((L + V).normalized()));;
                }
                if (specular_factor > 0.0f)
                    Fs = material->reflectivity * (powf(specular_factor, exponent) * (1.0f - material->roughness));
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

    INLINE_XPU bool shadeFromEmissiveQuads(const Geometry* geometries, u32 geometry_count, const Material* materials, Color &color) {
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
            shadow_ray.localize(Ro, L, *xform);
            shadow_hit.distance = INFINITY;
            shadow_ray.direction = shadow_ray.direction.normalized();
            if (shadow_ray.hitsDefaultQuad(shadow_hit, emissive_quad->flags & GEOMETRY_IS_TRANSPARENT))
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

                    shadow_ray.localize(Ro, L, shadowing_geo->transform);
                    shadow_hit.distance = INFINITY;
                    shadow_ray.direction = shadow_ray.direction.normalized();
                    f32 d = 1.0f;
                    if (shadowing_geo->type == GeometryType_Sphere) {
                        if (shadow_ray.hitsDefaultSphere(shadow_hit, shadowing_geo->flags & GEOMETRY_IS_TRANSPARENT, &sphere_squared_distance_To_center)) {
                            d -= (1.0f - sqrtf(sphere_squared_distance_To_center)) /
                                 (shadow_hit.distance * emission_intensity * 3.0f);
                        }
                    } else if (shadowing_geo->type == GeometryType_Quad) {
                        if (shadow_ray.hitsDefaultQuad(shadow_hit, shadowing_geo->flags & GEOMETRY_IS_TRANSPARENT))
                            d -= 3.0f * (1.0f - Max(abs(shadow_hit.position.x), abs(shadow_hit.position.z))) /
                                (shadow_hit.distance * emission_intensity);
                    }
                    shaded_light = Min(shaded_light, d);
                }

                if (shaded_light > 0.0f) {
                    radianceFraction();
                    color = (Fd + Fs).mulAdd(materials[emissive_quad->material_id].emission * (emission_intensity * shaded_light * 7.0f), color);
                }
            }
        }

        return found;
    }

    INLINE_XPU Color shadePixelDebug(
        Ray& ray,
        RayHit &hit,
        const RayTracerSettings &settings,
        const CameraRayProjection &projection,
        const Material *materials,
        const Texture *textures = nullptr) {
        prepareForShading(ray, hit, projection, materials, textures);
        const f32 depth = projection.getDepthAt(hit.position);
        switch (settings.render_mode) {
            case RenderMode_UVs      : return getColorByUV(hit.uv);
            case RenderMode_Depth    : return getColorByDistance(hit.distance);
            case RenderMode_CameraPos: return fractionColor(projection.getInCameraSpace(hit.position));
            case RenderMode_Positions: return positionColor(hit.position);
            case RenderMode_Normals  : return directionToColor(hit.normal);
            case RenderMode_NormalMap: return sampleNormal(*material, hit, textures);
            case RenderMode_MipLevel : return textures ? settings.mip_level_colors[textures[0].mipLevel(hit.uv_coverage)] : Grey;
            case RenderMode_Albedo   : return albedo_from_map;
            default: break;
        }
        return Black;
    }
};