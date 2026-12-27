#include <owl/owl_device.h>

#include "optix_shared_host_device.h"
#include "./surface_shader.h"

__constant__ OptixGlobals optixLaunchParams;


struct PerRayData {
    RayHit hit;
};

OPTIX_CLOSEST_HIT_PROGRAM(GeometriesCH)()
{
    uint3 idx = optixGetLaunchIndex();
    const Dimensions &dim = optixLaunchParams.render_data.dim;
    if (idx.x >= dim.width) return;
    if (idx.y >= dim.height) return;

    auto &prd = owl::getPRD<PerRayData>();

    RayHit& hit{prd.hit};
    prd.hit.id = optixGetInstanceId();
    prd.hit.found = true;

    vec3 Ng;

    if (optixIsTriangleHit()) {
        const auto& geom = owl::getProgramData<GeomData>();

        // Left-handed front-face winding (OptiX uses right-handed winding by default)
        hit.from_behind = optixIsTriangleFrontFaceHit();

        const u32* indices = geom.indices[optixGetPrimitiveIndex()].ids;

        const u32 i1 = indices[0];
        const u32 i2 = indices[1];
        const u32 i3 = indices[2];

        const vec3 v1 = geom.vertices[i1];
        const vec3 v2 = geom.vertices[i2];
        const vec3 v3 = geom.vertices[i3];

        hit.distance = optixGetRayTmax();

        // Left-handed geometric normal (matches (v2 - v1) x_LH (v3 - v1))
        hit.normal = (v3 - v1).cross(v2 - v1);
        const f32 area_of_parallelogram = hit.normal.length();
        Ng = hit.normal / area_of_parallelogram;

        // OptiX barycentrics: .x = weight of v2, .y = weight of v3
        const vec2 barycentric_coords = optixGetTriangleBarycentrics();
        const f32 a = barycentric_coords.y; // weight for v3 / n3 / uv3
        const f32 b = barycentric_coords.x; // weight for v2 / n2 / uv2
        const f32 c = 1.0f - a - b;         // weight for v1 / n1 / uv1

        if (geom.flags & GEOM_HAS_NORMALS) {
            vec3 n1 = geom.normals[i1];
            vec3 n2 = geom.normals[i2];
            vec3 n3 = geom.normals[i3];
            hit.normal.x = fast_mul_add(n3.x, a, fast_mul_add(n2.x, b, n1.x * c));
            hit.normal.y = fast_mul_add(n3.y, a, fast_mul_add(n2.y, b, n1.y * c));
            hit.normal.z = fast_mul_add(n3.z, a, fast_mul_add(n2.z, b, n1.z * c));
        } else hit.normal = Ng;

        if (geom.flags & GEOM_HAS_UVS) {
            const vec2 uv1 = geom.uvs[i1];
            const vec2 uv2 = geom.uvs[i2];
            const vec2 uv3 = geom.uvs[i3];
            hit.uv.x = fast_mul_add(uv3.x, a, fast_mul_add(uv2.x, b, uv1.x * c));
            hit.uv.y = fast_mul_add(uv3.y, a, fast_mul_add(uv2.y, b, uv1.y * c));

            const f32 area_of_uv = (uv2.x - uv1.x) * (uv3.y - uv1.y) -
                                   (uv3.x - uv1.x) * (uv2.y - uv1.y);
            hit.uv_coverage = fabsf(area_of_uv / area_of_parallelogram);
        } else {
            hit.uv_coverage = 1.0f;
            hit.uv.x = 0.0f;
            hit.uv.y = 0.0f;
        }
    } else Ng = hit.normal;

    const vec3 world_ray_dir  = optixGetWorldRayDirection();
    const vec3 object_ray_dir = optixTransformVectorFromWorldToObjectSpace(world_ray_dir);
    hit.NdotRd = fabsf(Ng.dot(object_ray_dir));
}

OPTIX_RAYGEN_PROGRAM(renderFrame)()
{
    uint3 idx = optixGetLaunchIndex();
    const Dimensions &dim = optixLaunchParams.render_data.dim;
    if (idx.x >= dim.width) return;
    if (idx.y >= dim.height) return;

    const CameraRayProjection& projection{optixLaunchParams.render_data.projection};
    const RayTracerSettings& settings{optixLaunchParams.render_data.settings};
    const Geometry* geometries{optixLaunchParams.geometries};
    const Texture* textures{optixLaunchParams.textures};
    const Material* materials{optixLaunchParams.materials};
    const Light* lights{optixLaunchParams.lights};
    auto& world{optixLaunchParams.world};
    // const u32 geometry_count = optixLaunchParams.render_data.scene_counts.geometries;
    const u32 lights_count = optixLaunchParams.render_data.scene_counts.lights;

    Color color{Black};

    f32 hit_distance = CUDART_INF;
    Ray ray, shadow_ray;
    ray.pixel_coords.x = idx.x;
    ray.pixel_coords.y = idx.y;
    ray.reset(projection.camera_position, projection.getRayDirectionAt(idx.x, idx.y).normalized());
    owl::Ray owlRay((owl::vec3f)ray.origin, (owl::vec3f)ray.direction, TRACE_OFFSET,hit_distance);

    LightTracer light_tracer{};
    SurfaceShader surface;
    PerRayData prd;
    RayHit& hit{prd.hit};
    // RayHit shadow_hit;

    if (settings.render_mode == RenderMode_Beauty) {
        Color current_color, next_throughput, throughput = 1.0f;
        u32 depth_left = settings.max_depth;
        ray.depth = 1;

        while (depth_left) {
            current_color = Black;

            hit.id = (u32)(-1);
            hit.found = false;
            owl::traceRay(world, owlRay, prd);
            if (hit.found) {
                hit_distance = hit.distance;
                surface.geometry = &geometries[prd.hit.id];
                surface.material = &materials[surface.geometry->material_id];
                if (surface.material->isEmissive() && surface.geometry->type == GeometryType_Quad && !hit.from_behind) {
                    depth_left = 0;
                    current_color = surface.material->emission;
                } else {
                    surface.prepareForShading(ray, hit, projection, materials, textures);
                    // if (depth_left == settings.max_depth) depth = projection.getDepthAt(hit.position);

                    // Point / Directional lights:
                    if (lights && lights_count > 0) {
                        for (u32 i = 0; i < lights_count; i++) {
                            const Light& light{lights[i]};
                            if (surface.isFacingLight(light)) {
                                bool in_shadow = false;
                                if (light.flags & Light_IsShadowing) {
                                    // shadow_hit.distance = surface.Ld;
                                    shadow_ray.origin = surface.P;
                                    shadow_ray.direction = surface.L;
                                    shadow_ray.reset(shadow_ray.direction.scaleAdd(TRACE_OFFSET, shadow_ray.origin), shadow_ray.direction);
                                    owlRay = owl::Ray((owl::vec3f)shadow_ray.origin, (owl::vec3f)shadow_ray.direction, TRACE_OFFSET,surface.Ld);
                                    hit.found = false;
                                    owl::traceRay(world, owlRay, prd);
                                    in_shadow = hit.found;
                                }
                                if (!in_shadow)
                                    surface.shadeFromLight(light, current_color);
                            }
                        }
                    }

                    // Area Lights:
                    // if (scene.flags & SCENE_HAD_EMISSIVE_QUADS)
                        // surface.shadeFromEmissiveQuads(geometries, geometry_count, materials, current_color);

                    // Image Based Lighting:
                    surface.shadeFromIBL(settings, textures, current_color);

                    if ((surface.material->isReflective() ||
                         surface.material->isRefractive()) &&
                        --depth_left) {
                        ray.depth++;
                        // scene_tracer.aux_ray.depth++;
                        surface.F = schlickFresnel(clampedValue(surface.N.dot(surface.R)), surface.material->reflectivity);
                        next_throughput = surface.refracted ? (1.0f - surface.F) : surface.F;
                        ray.reset(surface.P, surface.RF);
                        owlRay = owl::Ray((owl::vec3f)ray.origin, (owl::vec3f)ray.direction, TRACE_OFFSET,CUDART_INF);
                    } else depth_left = 0;
                }
            } else { // Miss:
                depth_left = 0;
                if (settings.skybox_color_texture_id >= 0)
                    current_color = sampleSkyboxColor(ray.direction, settings, textures);
            }

            if (lights && lights_count > 0) {
                for (u32 i = 0; i < lights_count; i++) {
                    const Light& light{lights[i]};
                    if (light_tracer.hitLight(light, ray, shadow_ray, hit_distance))
                        current_color = light.color.scaleAdd(pow(light_tracer.integrateDensity(), 8.0f) * 4, current_color);
                }
            }

            color = current_color.mulAdd(throughput, color);
            throughput *= next_throughput;
        }

        color.applyToneMapping();
    } else {
        hit.id = (u32)(-1);
        hit.found = false;
        owl::traceRay(world, owlRay, prd);
        if (hit.found) {
            surface.geometry = &geometries[prd.hit.id];
            surface.prepareForShading(ray, hit, projection, materials, textures);
            color = surface.shadePixelDebug(ray, hit, settings, projection, materials, textures);
        }
    }

    optixLaunchParams.render_data.content[dim.width * idx.y + idx.x] = color.toByteColor().value;
}


OPTIX_INTERSECT_PROGRAM(CustomInters)()
{
    const vec3 origin     = optixGetObjectRayOrigin();
    const vec3 direction  = optixGetObjectRayDirection();
    auto &prd = owl::getPRD<PerRayData>();

    prd.hit.found = false;

    Ray ray;
    ray.reset(origin, direction);

    RayHit test_hit;
    test_hit.distance = optixGetRayTmax();

    bool found = false;
    switch (owl::getProgramData<CustomGeomData>().type) {
        case GeometryType_Quad  : found = ray.hitsDefaultQuad(test_hit); break;
        case GeometryType_Box   : found = ray.hitsDefaultBox(test_hit) != BoxSide_None; break;
        case GeometryType_Sphere: found = ray.hitsDefaultSphere(test_hit); break;
        case GeometryType_Tet   : found = ray.hitsDefaultTetrahedron(test_hit); break;
        default: break;
    }

    if (found && test_hit.distance >= optixGetRayTmin() && test_hit.distance < optixGetRayTmax()) {
        prd.hit = test_hit;
        prd.hit.found = true;
        optixReportIntersection(prd.hit.distance, 0);
    }
}














//
//
//
//
// struct PerRayData {
//     RayHit hit;
//     // bool hadHit = false;
//     // bool vertexOverflow = false;
//     // bool indexOverflow = false;
//     // bool pad;
// };
//
// OPTIX_CLOSEST_HIT_PROGRAM(GeometriesCH)()
// {
//     uint3 idx = optixGetLaunchIndex();
//     const Dimensions &dim = optixLaunchParams.render_data.dim;
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//
//     uint32_t instance_id = optixGetInstanceId();
//
//     auto &prd = owl::getPRD<PerRayData>();
//     // int primID = optixGetPrimitiveIndex();
//     // int instID = optixGetInstanceIndex();
//
//     RayHit& hit{prd.hit};
//     prd.hit.id = instance_id;
//     prd.hit.found = true;
//
//     vec3 Ng;
//
//     if (optixIsTriangleHit()) {
//         const auto& geom = owl::getProgramData<GeomData>();
//
//         // Left-handed front-face winding (OptiX uses right-handed winding by default)
//         hit.from_behind = optixIsTriangleFrontFaceHit();
//
//         // prd.indexOverflow = primID >= geom.index_count || primID < 0;
//
//         const u32* indices = geom.indices[optixGetPrimitiveIndex()].ids;
//
//         const u32 i1 = indices[0];
//         const u32 i2 = indices[1];
//         const u32 i3 = indices[2];
//         // prd.vertexOverflow = i1 >= geom.vertex_count || i1 < 0 ||
//         //                      i2 >= geom.vertex_count || i2 < 0 ||
//         //                      i3 >= geom.vertex_count || i3 < 0;
//         // if (prd.vertexOverflow) return;
//
//         const vec3 v1 = geom.vertices[i1];
//         const vec3 v2 = geom.vertices[i2];
//         const vec3 v3 = geom.vertices[i3];
//
//         hit.distance = optixGetRayTmax();
//
//
//         // Left-handed geometric normal (matches (v2 - v1) x_LH (v3 - v1))
//         hit.normal = (v3 - v1).cross(v2 - v1);
//         const f32 area_of_parallelogram = hit.normal.length();
//         Ng = hit.normal / area_of_parallelogram;
//
//         // OptiX barycentrics: .x = weight of v2, .y = weight of v3
//         const vec2 barycentric_coords = optixGetTriangleBarycentrics();
//         const f32 a = barycentric_coords.y; // weight for v3 / n3 / uv3
//         const f32 b = barycentric_coords.x; // weight for v2 / n2 / uv2
//         const f32 c = 1.0f - a - b;         // weight for v1 / n1 / uv1
//
//         if (geom.flags & GEOM_HAS_NORMALS) {
//             vec3 n1 = geom.normals[i1];
//             vec3 n2 = geom.normals[i2];
//             vec3 n3 = geom.normals[i3];
//             hit.normal.x = fast_mul_add(n3.x, a, fast_mul_add(n2.x, b, n1.x * c));
//             hit.normal.y = fast_mul_add(n3.y, a, fast_mul_add(n2.y, b, n1.y * c));
//             hit.normal.z = fast_mul_add(n3.z, a, fast_mul_add(n2.z, b, n1.z * c));
//         } else hit.normal = Ng;
//
//         if (geom.flags & GEOM_HAS_UVS) {
//             const vec2 uv1 = geom.uvs[i1];
//             const vec2 uv2 = geom.uvs[i2];
//             const vec2 uv3 = geom.uvs[i3];
//             hit.uv.x = fast_mul_add(uv3.x, a, fast_mul_add(uv2.x, b, uv1.x * c));
//             hit.uv.y = fast_mul_add(uv3.y, a, fast_mul_add(uv2.y, b, uv1.y * c));
//
//             const f32 area_of_uv = (uv2.x - uv1.x) * (uv3.y - uv1.y) -
//                                    (uv3.x - uv1.x) * (uv2.y - uv1.y);
//             hit.uv_coverage = fabsf(area_of_uv / area_of_parallelogram);
//         } else {
//             hit.uv_coverage = 1.0f;
//             hit.uv.x = 0.0f;
//             hit.uv.y = 0.0f;
//         }
//     } else {
//         Ng = hit.normal;
//         // kind is whatever 0..127 value you passed to optixReportIntersection()
//         // hit.from_behind = optixGetHitKind() & 1;
//         //
//         // hit.normal.x = __uint_as_float(optixGetAttribute_0());
//         // hit.normal.y = __uint_as_float(optixGetAttribute_1());
//         // hit.normal.z = __uint_as_float(optixGetAttribute_2());
//         //
//         // hit.uv.x = __uint_as_float(optixGetAttribute_3());
//         // hit.uv.y = __uint_as_float(optixGetAttribute_4());
//         // hit.uv_coverage = __uint_as_float(optixGetAttribute_5());
//     }
//     const vec3 world_ray_dir  = optixGetWorldRayDirection();
//     const vec3 object_ray_dir = optixTransformVectorFromWorldToObjectSpace(world_ray_dir);
//     // hit.normal = hit.normal.normalized();
//     hit.NdotRd = fabsf(Ng.dot(object_ray_dir));
//     // hit.normal = optixTransformNormalFromObjectToWorldSpace(hit.normal);
//     // hit.normal = hit.normal.normalized();
//     // hit.NdotRd = fabsf(hit.normal.dot(((vec3)optixGetWorldRayDirection()).normalized()));
//     // hit.NdotRd = fabsf(hit.normal.dot(((vec3)optixGetObjectRayDirection()).normalized()));
//
//      // owl::vec3f dir = optixGetWorldRayDirection();
//
//     // "geom ID" shading - color primarily from object, no matter which
//     // instnace of it it we hit.
//     // int geomID = optixGetSbtGASIndex();
//     // owl::vec3f baseColor
//     //   = 0.2f*owl::randomColor(primID)
//     //   + 0.8f*owl::randomColor(geomID);
//
//     // "instance ID" shading - shade color primarily from instance index
//     // owl::vec3f baseColor
//     //   = 0.2f*owl::randomColor(primID)
//     //   + 0.8f*owl::randomColor(instID);
//
//
//     // prd.baseColor = baseColor;
// }
//
//
// OPTIX_RAYGEN_PROGRAM(renderFrame)()
// {
//     uint3 idx = optixGetLaunchIndex();
//     const Dimensions &dim = optixLaunchParams.render_data.dim;
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//
//     const CameraRayProjection& projection{optixLaunchParams.render_data.projection};
//
//     Ray ray;
//     ray.pixel_coords.x = idx.x;
//     ray.pixel_coords.y = idx.y;
//     ray.reset(projection.camera_position, projection.getRayDirectionAt(idx.x, idx.y).normalized());
//
//     // generate the OWL ray, and trace it into the scene
//     owl::Ray owlRay((owl::vec3f)ray.origin, (owl::vec3f)ray.direction, 0.f,CUDART_INF);
//
//     PerRayData prd;
//     prd.hit.id = (u32)(-1);
//     prd.hit.found = false;
//
//     // prd.vertexOverflow = false;
//     // prd.indexOverflow = false;
//     /* pass (reference to) PRD as third param; traceRay() is templated
//        over the type of that third param (optixTrace only needs a
//        pointer, anyway), so you can pass whatever struct type want */
//     owl::traceRay(optixLaunchParams.world, owlRay, prd);
//
//     // if (scene.lights)
//     //     for (u32 i = 0; i < scene.counts.lights; i++)
//     //         surface.shadeFromLight(scene.lights[i], scene, scene_tracer, current_color);
//     //
//     // // Area Lights:
//     // if (scene.flags & SCENE_HAD_EMISSIVE_QUADS)
//     //     surface.shadeFromEmissiveQuads(scene, current_color);
//     //
//     // // Image Based Lighting:
//     // if (settings.skybox_irradiance_texture_id >= 0 &&
//     //     settings.skybox_radiance_texture_id >= 0) {
//     //     surface.L = surface.N;
//     //     surface.NdotL = 1.0f;
//     //     Color D{scene.textures[settings.skybox_irradiance_texture_id].sampleCube(surface.N.x,surface.N.y,surface.N.z).color};
//     //     Color S{scene.textures[settings.skybox_radiance_texture_id  ].sampleCube(surface.R.x,surface.R.y,surface.R.z).color};
//     //     surface.radianceFraction();
//     //     current_color = D.mulAdd(surface.Fd, surface.Fs.mulAdd(S, current_color));
//     //     }
//
//     uint32_t pixelValue = 0;
//     if (!prd.hit.found) {
//         // const uint32_t bgColor = 0xffdddddd;
//         // pixelValue = bgColor;
//     } else {
//         // float eyelightTerm = fabsf(prd.hit.normal.dot((vec3)normalize(owlRay.direction)));
//         // owl::vec3f shadeColor = (.2f+.6f*eyelightTerm);//*prd.hit.baseColor;
//         // poor-man's gamma correction
//         // shadeColor = sqrt(shadeColor);
//         // pixelValue = Color(shadeColor.x, shadeColor.y, shadeColor.z).toByteColor().value;
//         // pixelValue = Color(prd.indexOverflow ? Green : (prd.vertexOverflow ? Blue : Magenta)).toByteColor().value;
//         // pixelValue = Color(Magenta).toByteColor().value;
//
//         // if (prd.hit.id != (u32)(-1)) {
//         //     if (prd.hit.id < optixLaunchParams.render_data.scene_counts.geometries) {
//                 SurfaceShader surface;
//                 surface.geometry = &optixLaunchParams.geometries[prd.hit.id];
//                 // if (surface.geometry->material_id < optixLaunchParams.render_data.scene_counts.materials) {
//                     Color color = surface.shadePixelDebug(ray, prd.hit, optixLaunchParams.render_data.settings, projection, optixLaunchParams.materials, optixLaunchParams.textures);
//                     pixelValue = color.toByteColor().value;
//                 // } else pixelValue = Color(Cyan).toByteColor().value;
//         //     } else pixelValue = Color(Green).toByteColor().value;
//         // } else pixelValue = Color(Red).toByteColor().value;
//     }
//
//     u32* content = optixLaunchParams.render_data.content;
//     content[dim.width * idx.y + idx.x] = pixelValue;
// }










// #if 0
    // set pixel to some pseudo-random color based on prim
    // ID. owl-device has some helper functions for doing this, as well
    // as for converting from float3 color to rgba8.
    // int primID = optixGetPrimitiveIndex();
    // Color shadeColor = owl::randomColor(primID);
// #else
    // set pixel color to barycentric coordinates of hit
    // vec2 bary = optixGetTriangleBarycentrics();
    // Color shadeColor = { bary.x, bary.y, 1.f-bary.x-bary.y };
// #endif

//
// OPTIX_RAYGEN_PROGRAM(renderTestFrame)()
// {
//     uint3 idx = optixGetLaunchIndex();
//     const Dimensions &dim = optixLaunchParams.render_data.dim;
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//     const CameraRayProjection &projection = optixLaunchParams.render_data.projection;
//     const RayTracerSettings &settings = optixLaunchParams.render_data.settings;
//     u32* content = optixLaunchParams.render_data.content;
//
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//
//     // // compute rgba values for a simple test pattern
//     // uint32_t r = idx.x & 0xff;
//     // uint32_t g = idx.y & 0xff;
//     // uint32_t b = (idx.x + idx.y) & 0xff;
//     // uint32_t a = 0xff;
//     //
//     // content[dim.width * idx.y + idx.x]
//     //   = (r << 0)
//     //   | (g << 8)
//     //   | (b << 16)
//     //   | (a << 24);
//     d_render(optixLaunchParams.scene, settings, projection, dim, content, (i32)idx.x, (i32)idx.y);
// }
//

// OPTIX_MISS_PROGRAM(missProg)()
// {
//     uint3 idx = optixGetLaunchIndex();
//     const Dimensions &dim = optixLaunchParams.render_data.dim;
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//
//     u32* content = optixLaunchParams.render_data.content;
//     content[dim.width * idx.y + idx.x] = 0xffffffff;
// }


//
// OPTIX_MISS_PROGRAM(missProg)()
// {
//     uint3 idx = optixGetLaunchIndex();
//     const Dimensions &dim = optixLaunchParams.render_data.dim;
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//
//     u32* content = optixLaunchParams.render_data.content;
//     content[dim.width * idx.y + idx.x] = 0xffdddddd;
// }
//
// OPTIX_CLOSEST_HIT_PROGRAM(TrianglesCH2)()
// {
//     uint3 idx = optixGetLaunchIndex();
//     const Dimensions &dim = optixLaunchParams.render_data.dim;
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//
//     u32* content = optixLaunchParams.render_data.content;
//     content[dim.width * idx.y + idx.x] = Color(Magenta).toByteColor().value;;
// }
//
// OPTIX_RAYGEN_PROGRAM(renderTestFrame)()
// {
//     uint3 idx = optixGetLaunchIndex();
//     const Dimensions &dim = optixLaunchParams.render_data.dim;
//     if (idx.x >= dim.width) return;
//     if (idx.y >= dim.height) return;
//
//     // generate the OWL ray, and trace it into the scene
//     owl::Ray ray(
//         (owl::vec3f)optixLaunchParams.render_data.projection.camera_position,
//         (owl::vec3f)optixLaunchParams.render_data.projection.getRayDirectionAt(idx.x, idx.y),
//         0.f,CUDART_INF);
//
//   // we'll introduce what per ray data is in the next example, but
//   // already need 'something' to pass to traceRays(), so let's just
//   // use some dummy integer value.
//   int someDummyPerRayData = 0;
//   owl::traceRay(optixLaunchParams.world,ray,someDummyPerRayData);
//
//   // in this example, there is nothing more to do here - the CH and
//   // miss programs write into the frame buffer directly, so our job
//   // here is done
// }



/*
pointer to the SBT data we created"
const void *geomData,

return value: the bounding
    box fo the given primitivie
    for which this program is
    being run
box3f &primBounds,

the prim index for which we
are to compute the BBox
int primID)
 */
// OPTIX_BOUNDS_PROGRAM(CustomBounds)(const void *geomData, owl::box3f &primBounds, const int32_t)
// {
//     const GeometryType type = ((const CustomGeomData*)geomData)->type;
//     primBounds.upper = type == GeometryType_Tet ? TET_MAX : 1.0f;
//     primBounds.lower = -primBounds.upper.x;
//     if (type == GeometryType_Quad) {
//         primBounds.lower.y = -EPS;
//         primBounds.upper.y = EPS;
//     }
// }