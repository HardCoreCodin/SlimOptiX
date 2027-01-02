#pragma once

#include <cuda_runtime.h>
#include <numeric>
#include <owl/owl.h>
#include "./optix_shared_host_device.h"

#include "../math/utils.h"

#include <vector>
#include "miniScene/Scene.h"
#include "../scene/scene.h"

// extern "C"       char  renderer_optix_ptx[];

extern "C"        uint8_t  renderer_optix_optixir[];
extern "C" const uint32_t renderer_optix_optixir_length;

static constexpr const char* RG_SHADER = "renderFrame";
static constexpr const char* CH_SHADER = "GeometriesCH";
static constexpr const char* IS_SHADER = "CustomInters";
static constexpr const char* BD_SHADER = "CustomBounds";


enum CustomGeoType {
    CUSTOM_GEO_TYPE_BOX = 0,
    CUSTOM_GEO_TYPE_QUAD,
    CUSTOM_GEO_TYPE_SPHERE,
    CUSTOM_GEO_TYPE_TETRAHEDRON,

    CUSTOM_GEO_TYPE_COUNT
};


struct OptiXRenderer {
    OWLContext      owl = 0;
    OWLModule       mod;
    OWLRayGen       rg = 0;
    OWLLaunchParams lp = 0;
    OWLGeomType     gt = 0;
    OWLGeomType     gt_custom = 0;
    OWLGroup        blas_custom[CUSTOM_GEO_TYPE_COUNT];
    OWLGroup        tlas = 0;

    bool hasCustomGeo = false;

    std::vector<uint32_t> geometry_ids;
    std::vector<owl4x3f> instanceTransforms;

    static owl4x3f convertXform(const Transform& transform) {
        mat4 mat = Mat4(transform.orientation, transform.scale, transform.position);

        owl4x3f xform;

        xform.t.x = mat.W.x;
        xform.t.y = mat.W.y;
        xform.t.z = mat.W.z;

        xform.vx.x = mat.X.x;
        xform.vx.y = mat.X.y;
        xform.vx.z = mat.X.z;

        xform.vy.x = mat.Y.x;
        xform.vy.y = mat.Y.y;
        xform.vy.z = mat.Y.z;

        xform.vz.x = mat.Z.x;
        xform.vz.y = mat.Z.y;
        xform.vz.z = mat.Z.z;

        return xform;
    }

    void updateTransforms(const SceneData& scene) {
        if (geometry_ids.empty())
            return;

        u32 i = 0;
        for (const uint32_t id : geometry_ids)
            instanceTransforms[i++] = convertXform(scene.geometries[id].transform);

        owlInstanceGroupSetTransforms(tlas, 0, (f32*)instanceTransforms.data(), OWL_MATRIX_FORMAT_OWL);
        owlGroupBuildAccel(tlas);
    }

    void buildPipeline() {
        owl = owlContextCreate(nullptr,1);
        assert(owl && "could not create context");

        // mod = owlModuleCreate(owl, renderer_optix_ptx);
        mod = owlModuleCreateFromIR(owl, renderer_optix_optixir, renderer_optix_optixir_length);
        assert(mod && "could not create module");

        OWLVarDecl rgVars[] = { { nullptr } };
        rg  = owlRayGenCreate(owl,mod, RG_SHADER, 0, rgVars, -1);
        assert(rg && "could not create raygen");

        OWLVarDecl lpVars[] = {
            { "render_data",OWL_USER_TYPE(RenderData),OWL_OFFSETOF(OptixGlobals, render_data) },
            { "geometries", OWL_RAW_POINTER,          OWL_OFFSETOF(OptixGlobals, geometries) },
            { "materials",  OWL_RAW_POINTER,          OWL_OFFSETOF(OptixGlobals, materials) },
            { "textures",   OWL_RAW_POINTER,          OWL_OFFSETOF(OptixGlobals, textures) },
            { "lights",     OWL_RAW_POINTER,          OWL_OFFSETOF(OptixGlobals, lights) },
            { "world"      ,OWL_GROUP,                OWL_OFFSETOF(OptixGlobals, world) },
            { nullptr }
        };
        lp  = owlParamsCreate(owl,sizeof(OptixGlobals), lpVars,-1);
        assert(lp && "could not create launch params");

        // OWLMissProg miss = owlMissProgCreate(owl, mod,"missProg", 0, nullptr,-1);
        // assert(miss && "could not create miss program");

        OWLVarDecl gtVars[] = {
            { "indices",   OWL_BUFPTR, OWL_OFFSETOF(GeomData,indices) },
            { "vertices",  OWL_BUFPTR, OWL_OFFSETOF(GeomData,vertices) },
            { "normals",  OWL_BUFPTR, OWL_OFFSETOF(GeomData,normals) },
            { "uvs",  OWL_BUFPTR, OWL_OFFSETOF(GeomData,uvs) },
            { "type", OWL_USER_TYPE(GeometryType), OWL_OFFSETOF(GeomData,type) },
            { "flags", OWL_BYTE, OWL_OFFSETOF(GeomData,flags) },
            { nullptr },
        };
        gt = owlGeomTypeCreate(owl,OWL_GEOM_TRIANGLES, sizeof(GeomData), gtVars,-1);
        assert(gt && "could not create geometry type");

        owlGeomTypeSetClosestHit(gt, 0, mod, CH_SHADER);

        if (hasCustomGeo) {
            OWLVarDecl gtCustomVars[] = {
                { "type",  OWL_USER_TYPE(GeometryType), OWL_OFFSETOF(CustomGeomData, type) },
                { nullptr },
            };
            gt_custom = owlGeomTypeCreate(owl,OWL_GEOM_USER, sizeof(CustomGeomData), gtCustomVars,-1);
            assert(gt_custom && "could not create custom geometry type");

            // owlGeomTypeSetBoundsProg(gt_custom, mod, BD_SHADER);
            owlGeomTypeSetIntersectProg(gt_custom, 0, mod, IS_SHADER);
            owlGeomTypeSetClosestHit(gt_custom, 0, mod, CH_SHADER);
        }

        owlBuildPrograms(owl);
        owlBuildPipeline(owl);
    }

    void buildSceneGeometry(const SceneData &scene) {
        u32 max_triangle_count = 0;
        for (u32 i = 0; i < scene.counts.meshes; i++) {
            const Mesh& mesh{scene.meshes[i]};
            if (mesh.triangle_count > max_triangle_count)
                max_triangle_count = mesh.triangle_count;
        }

        std::vector<OWLGroup> blases(scene.counts.meshes);
        std::vector<vec3> vertices(max_triangle_count * 3);
        std::vector<vec3> normals(max_triangle_count * 3);
        std::vector<vec2> uvs(max_triangle_count * 3);
        std::vector<u32> indices(max_triangle_count * 3);
        std::iota(indices.begin(), indices.end(), 0);

        const bool flip_winding_order = true;
        for (u32 i = 0; i < scene.counts.meshes; i++) {
            const Mesh& mesh{scene.meshes[i]};

            u32 vertex_count = 0;
            for (u32 triangle_index = 0; triangle_index < mesh.triangle_count; triangle_index++) {
                for (u32 vertex_num = 0; vertex_num < 3; vertex_num++, vertex_count++) {
                    u32 v = vertex_num == 0 || !flip_winding_order ? vertex_num : (vertex_num == 2 ? 1 : 2);
                    vertices[vertex_count] = mesh.vertex_positions[mesh.vertex_position_indices[triangle_index].ids[v]];
                    if (mesh.normals_count)  normals[vertex_count] = mesh.vertex_normals[  mesh.vertex_normal_indices[  triangle_index].ids[v]];
                    if (mesh.uvs_count)      uvs[vertex_count] = mesh.vertex_uvs[          mesh.vertex_uvs_indices[     triangle_index].ids[v]];
                }
            }

            assert(vertex_count == (mesh.triangle_count * 3) && "wat");

            OWLGeom geom = owlGeomCreate(owl, gt);
            assert(geom && "could not create geometry from geom type");

            OWLBuffer indicesBuffer = owlDeviceBufferCreate(owl,OWL_UINT3, mesh.triangle_count,indices.data());
            assert(indicesBuffer && "could not create indices buffer");
            owlTrianglesSetIndices(geom, indicesBuffer, mesh.triangle_count, sizeof(u32) * 3, 0);
            owlGeomSetBuffer(geom,"indices", indicesBuffer);
            owlBufferRelease(indicesBuffer);

            OWLBuffer verticesBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT3, vertex_count,vertices.data());
            assert(verticesBuffer && "could not create vertices buffer");
            owlTrianglesSetVertices(geom, verticesBuffer, vertex_count, sizeof(vec3), 0);
            owlGeomSetBuffer(geom,"vertices",verticesBuffer);
            owlBufferRelease(verticesBuffer);

            if (mesh.normals_count) {
                OWLBuffer normalsBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT3, vertex_count,normals.data());
                assert(normalsBuffer && "could not create normals buffer");
                owlGeomSetBuffer(geom,"normals",normalsBuffer);
                owlBufferRelease(normalsBuffer);
            }

            if (mesh.uvs_count) {
                OWLBuffer uvsBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT2, vertex_count,uvs.data());
                assert(uvsBuffer && "could not create uvs buffer");
                owlGeomSetBuffer(geom,"uvs",uvsBuffer);
                owlBufferRelease(uvsBuffer);
            }

            GeometryType type{GeometryType_Mesh};
            owlGeomSetRaw(geom, "type", &type);
            owlGeomSet1uc(geom, "flags", (u8)(1 * (mesh.normals_count > 0) + 2 * (mesh.uvs_count > 0)));

            OWLGroup blas = owlTrianglesGeomGroupCreate(owl,1, &geom);
            assert(blas && "could not create bottom level accel struct group");
            owlGroupBuildAccel(blas);

            blases[i] = blas;
        }

        instanceTransforms.reserve(scene.counts.geometries);
        std::vector<OWLGroup> instancedBlases;
        instancedBlases.reserve(scene.counts.geometries);

        for (const uint32_t id : geometry_ids) {
            const Geometry& geo{scene.geometries[id]};
            if (geo.type == GeometryType_Mesh) {
                instancedBlases.push_back(blases[geo.id]);
            } else {
                const CustomGeoType custom_geo_type{
                    geo.type == GeometryType_Box    ? CUSTOM_GEO_TYPE_BOX :
                    geo.type == GeometryType_Sphere ? CUSTOM_GEO_TYPE_SPHERE :
                    geo.type == GeometryType_Quad   ? CUSTOM_GEO_TYPE_QUAD : CUSTOM_GEO_TYPE_TETRAHEDRON
                };
                instancedBlases.push_back(blas_custom[custom_geo_type]);
            }

            instanceTransforms.push_back(convertXform(geo.transform));
        }

        tlas = owlInstanceGroupCreate(owl, instanceTransforms.size(), instancedBlases.data(), geometry_ids.data(), (float*)instanceTransforms.data());
        owlGroupBuildAccel(tlas);
    }

    void buildCustomGeometry() {
        for (int i = 0; i < CUSTOM_GEO_TYPE_COUNT; ++i) {
            const CustomGeoType custom_geom_type{(CustomGeoType)i};
            static_assert(sizeof(vec3) == 12);
            static_assert(sizeof(AABB) == 24);
            static_assert(offsetof(AABB, max) == 12);
            AABB aabb;
            aabb.max = custom_geom_type == CUSTOM_GEO_TYPE_TETRAHEDRON ? TET_MAX : 1.0f;
            aabb.min = -aabb.max.x;
            if (custom_geom_type == CUSTOM_GEO_TYPE_QUAD) {
                aabb.min.y = -EPS;
                aabb.max.y = EPS;
            }
            OWLBuffer buffer = owlDeviceBufferCreate(owl, OWL_USER_TYPE(AABB), 1, &aabb);
            OWLGeom geom = owlGeomCreate(owl, gt_custom);

            const GeometryType type{
                custom_geom_type == CUSTOM_GEO_TYPE_BOX    ? GeometryType_Box :
                custom_geom_type == CUSTOM_GEO_TYPE_SPHERE ? GeometryType_Sphere :
                custom_geom_type == CUSTOM_GEO_TYPE_QUAD   ? GeometryType_Quad : GeometryType_Tet
            };
            owlGeomSetRaw(geom, "type", &type);
            owlGeomSetPrimCount(geom, 1);
            owlGeomSetBoundsBuffer(geom, buffer);

            blas_custom[i] = owlUserGeomGroupCreate(owl, 1, &geom);
            owlGroupBuildAccel(blas_custom[i]);
        }
    }

    void init(const SceneData &scene, const SceneData &device_scene) {
        geometry_ids.clear();
        for (uint32_t i = 0; i < scene.counts.geometries; i++) {
            const Geometry& geo{scene.geometries[i]};
            if (geo.type == GeometryType_Mesh ||
                geo.type == GeometryType_Box ||
                geo.type == GeometryType_Quad ||
                geo.type == GeometryType_Tet) {
                geometry_ids.push_back(i);
                if (geo.type != GeometryType_Mesh)
                    hasCustomGeo = true;
            }
        }

        buildPipeline();
        if (hasCustomGeo)
            buildCustomGeometry();
        buildSceneGeometry(scene);

        owlBuildSBT(owl);
        owlParamsSetGroup(lp,"world", tlas);
        owlParamsSetPointer(lp,"geometries", device_scene.geometries);
        owlParamsSetPointer(lp,"materials", device_scene.materials);
        owlParamsSetPointer(lp,"textures", device_scene.textures);
        owlParamsSetPointer(lp,"lights", device_scene.lights);
    }

    void render(const RenderData &render_data) {
        owlParamsSetRaw(lp,"render_data", &render_data);
        owlLaunch2D(rg, render_data.dim.width, render_data.dim.height, lp);
    }

    ~OptiXRenderer() {
        owlParamsRelease(lp);
        owlRayGenRelease(rg);
        owlModuleRelease(mod);
        owlContextDestroy(owl);
    }

    OWLGroup buildBoxBlas() {
        OWLGeom geom = owlGeomCreate(owl,gt);
        assert(geom && "could not create geometry from geom type");

        std::vector<owl::vec3f> vertices = {
            { -.8f, -.8f, -.8f },
            { +.8f, -.8f, -.8f },
            { -.8f, -.8f, +.8f },
            { +.8f, -.8f, +.8f },
            { -.8f, +.8f, -.8f },
            { +.8f, +.8f, -.8f },
            { -.8f, +.8f, +.8f },
            { +.8f, +.8f, +.8f }
        };
        OWLBuffer verticesBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT3,vertices.size(),vertices.data());
        assert(verticesBuffer && "could not create vertices buffer");
        owlTrianglesSetVertices(geom, verticesBuffer, vertices.size(), sizeof(owl::vec3f), 0);

        std::vector<owl::vec3i> indices = {
            { 0,1,3 }, { 2,0,3 },
            { 5,7,6 }, { 5,6,4 },
            { 0,4,5 }, { 0,5,1 },
            { 2,3,7 }, { 2,7,6 },
            { 1,5,7 }, { 1,7,3 },
            { 4,0,2 }, { 4,2,6 }
        };
        OWLBuffer indicesBuffer = owlDeviceBufferCreate(owl,OWL_INT3,indices.size(),indices.data());
        assert(indicesBuffer && "could not create indices buffer");
        owlTrianglesSetIndices(geom, indicesBuffer, indices.size(), sizeof(owl::vec3i), 0);

        OWLGroup blas = owlTrianglesGeomGroupCreate(owl,1, &geom);
        assert(blas && "could not create bottom level accel struct group");
        owlGroupBuildAccel(blas);

        return blas;
    }

    void buildMiniScene(mini::Scene::SP &scene) {
        std::set<mini::Object::SP> uniqueObjectsInScene;
        for (auto inst : scene->instances) uniqueObjectsInScene.insert(inst->object);

        std::map<mini::Object::SP,OWLGroup> blasForObject;
        for (auto miniObject : uniqueObjectsInScene) {
            std::vector<OWLGeom> generatedGeoms;

            for (auto inputMesh : miniObject->meshes) {
                OWLGeom geom = owlGeomCreate(owl, gt);
                assert(geom && "could not create geometry from geom type");

                auto &vertices = inputMesh->vertices;
                OWLBuffer verticesBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT3,vertices.size(),vertices.data());
                assert(verticesBuffer && "could not create vertices buffer");
                owlTrianglesSetVertices(geom, verticesBuffer, vertices.size(), sizeof(owl::vec3f), 0);
                owlGeomSetBuffer(geom,"vertices",verticesBuffer);
                owlBufferRelease(verticesBuffer);

                auto &indices = inputMesh->indices;
                OWLBuffer indicesBuffer = owlDeviceBufferCreate(owl,OWL_UINT3,indices.size(),indices.data());
                assert(indicesBuffer && "could not create indices buffer");
                owlTrianglesSetIndices(geom, indicesBuffer, indices.size(), sizeof(owl::vec3ui), 0);
                owlGeomSetBuffer(geom,"indices",indicesBuffer);
                owlBufferRelease(indicesBuffer);

                auto &normals = inputMesh->normals;
                if (!normals.empty()) {
                    OWLBuffer normalsBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT3, normals.size(),normals.data());
                    assert(normalsBuffer && "could not create normals buffer");
                    owlGeomSetBuffer(geom,"normals",normalsBuffer);
                    owlBufferRelease(normalsBuffer);
                }

                auto &uvs = inputMesh->texcoords;
                if (!uvs.empty()) {
                    OWLBuffer uvsBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT2, uvs.size(),uvs.data());
                    assert(uvsBuffer && "could not create uvs buffer");
                    owlGeomSetBuffer(geom,"uvs",uvsBuffer);
                    owlBufferRelease(uvsBuffer);
                }

                u8 flags = 0;
                if (!normals.empty()) flags |= GEOM_HAS_NORMALS;
                if (!uvs.empty()) flags |= GEOM_HAS_UVS;
                GeometryType type{GeometryType_Mesh};
                owlGeomSetRaw(geom, "type", &type);
                owlGeomSet1uc(geom, "flags", flags);

                generatedGeoms.push_back(geom);
            }

            OWLGroup blas = owlTrianglesGeomGroupCreate(owl,generatedGeoms.size(),generatedGeoms.data());
            assert(blas && "could not create bottom level accel struct group");
            owlGroupBuildAccel(blas);

            blasForObject[miniObject] = blas;
        }

        std::vector<OWLGroup> instancedBlases;
        std::vector<owl4x3f> instanceTransforms;
        for (auto inst : scene->instances) {
            instanceTransforms.push_back((const owl4x3f&)inst->xfm);
            instancedBlases.push_back(blasForObject[inst->object]);
        }

        tlas = owlInstanceGroupCreate(owl,instanceTransforms.size(), instancedBlases.data(), nullptr, (float*)instanceTransforms.data());
        owlGroupBuildAccel(tlas);
    }

    void buildSingleBoxScene() {
        OWLGroup blas = buildBoxBlas();

        tlas = owlInstanceGroupCreate(owl,1, &blas);
        assert(tlas && "could not create instance/top level accel struct group");
        owlGroupBuildAccel(tlas);
    }

    void centerCamera(Camera &camera, const vec3& from, const vec3& at) {
        camera.position = from;
        camera.orientation.Z = (at - from).normalized();
        camera.orientation.X = camera.orientation.Z.cross(camera.orientation.Y);
        camera.orientation.Y = camera.orientation.X.cross(camera.orientation.Z);
    }

    void init(Camera &camera) {
        std::string sceneFileName = SAMPLES_DATA_DIR "/owls.mini";
        // std::string sceneFileName = SAMPLES_DATA_DIR "/ls.mini";
        mini::Scene::SP scene = mini::Scene::load(sceneFileName);

        owl::box3f worldBounds;
        (mini::box3f &)worldBounds = scene->getBounds();

        vec3 diag = (vec3)worldBounds.size();
        vec3 at   = (vec3)worldBounds.center();
        vec3 from = at + 1.5f * vec3{-.15f, .2f, +1.f} * diag.y;

        centerCamera(camera, from, at);

        buildPipeline();
        buildMiniScene(scene);

        owlBuildSBT(owl);
        owlParamsSetGroup(lp,"world", tlas);
    }
};