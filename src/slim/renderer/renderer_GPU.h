#pragma once

#include "./renderer_cuda.h"
#include "./optix_host.h"

#define USE_GPU_BY_DEFAULT true
#define SLIM_THREADS_PER_BLOCK 64

__constant__ SceneData d_scene;

RenderData t_render_data;
SceneData t_scene;

BVHNode *d_mesh_bvh_nodes;
Triangle *d_triangles;
TextureMip *d_texture_mips;
TexelQuad *d_texel_quads;


__global__ void d_kernel(RenderData render_data) {
    u32 i = blockDim.x * blockIdx.x + threadIdx.x;
    if (i >= render_data.dim.width_times_height)
        return;

    i32 x = (i32)(i % (u32)render_data.dim.width);
    i32 y = (i32)(i / (u32)render_data.dim.width);
    d_render(d_scene, render_data.settings, render_data.projection, render_data.dim, render_data.content, x, y);
}

void renderOnGPU(const Dimensions &dim, CameraRayProjection &projection, const RayTracerSettings &settings, OptiXRenderer &optix_renderer) {
    u32 pixel_count = dim.width_times_height; // * (canvas.antialias == SSAA ? 4 : 1);
    // u32 depths_count = canvas.dimensions.width_times_height * (canvas.antialias == NoAA ? 1 : 4);
    u32 threads = SLIM_THREADS_PER_BLOCK;
    u32 blocks  = pixel_count / threads;
    if (pixel_count < threads) {
        threads = pixel_count;
        blocks = 1;
    } else if (pixel_count % threads)
        blocks++;

    t_render_data.projection = projection;
    t_render_data.dim = dim;
    t_render_data.settings = settings;

    if (settings.useOptiX)
        optix_renderer.render(t_render_data);
    else
        d_kernel<<<blocks, threads>>>(t_render_data);

    checkErrors()

    downloadN(t_render_data.content, window::content, pixel_count)
}

void uploadGeometries(const Scene &scene) { if (scene.counts.geometries) uploadN(scene.geometries, t_scene.geometries, scene.counts.geometries) }
void uploadMaterials(const Scene &scene)  { if (scene.counts.materials)  uploadN(scene.materials,  t_scene.materials,  scene.counts.materials) }
void uploadCameras(const Scene &scene)    { if (scene.counts.cameras)    uploadN(scene.cameras,    t_scene.cameras,    scene.counts.cameras) }
void uploadLights(const Scene &scene)     { if (scene.counts.lights)     uploadN(scene.lights,     t_scene.lights,     scene.counts.lights) }

void uploadSceneBVH(const Scene &scene)   {
    if (scene.bvh.node_count   ) uploadN(scene.bvh.nodes,                 t_scene.bvh.nodes,                 scene.bvh.node_count)
    if (scene.counts.geometries) uploadN(scene.bvh_leaf_geometry_indices, t_scene.bvh_leaf_geometry_indices, scene.counts.geometries)
}

void initDataOnGPU(const Scene &scene, Camera &camera, OptiXRenderer& optix_renderer) {
    t_scene = scene;
    t_render_data.scene_counts = scene.counts;

    gpuErrchk(cudaMalloc(&t_render_data.content, sizeof(u32) * MAX_WINDOW_SIZE * 4))
    gpuErrchk(cudaMalloc(&t_scene.bvh_leaf_geometry_indices, sizeof(u32) * scene.counts.geometries))
    gpuErrchk(cudaMalloc(&t_scene.bvh.nodes,sizeof(BVHNode)  * scene.counts.geometries * 2))

    uploadSceneBVH(scene);

    u32 total_triangles = 0;

    if (scene.counts.geometries) {
        gpuErrchk(cudaMalloc(&t_scene.geometries,sizeof(Geometry) * scene.counts.geometries))
        uploadGeometries(scene);
    }

    if (scene.counts.materials) {
        gpuErrchk(cudaMalloc(&t_scene.materials,sizeof(Material) * scene.counts.materials))
        uploadMaterials(scene);
    }

    if (scene.counts.lights) {
        gpuErrchk(cudaMalloc(&t_scene.lights,    sizeof(Light)    * scene.counts.lights))
        uploadLights(scene);
    }

    if (scene.counts.cameras) {
        gpuErrchk(cudaMalloc(&t_scene.cameras,    sizeof(Camera)    * scene.counts.cameras))
        uploadCameras(scene);
    }

    if (scene.counts.meshes) {
        u32 total_bvh_nodes = 0;
        for (u32 i = 0; i < scene.counts.meshes; i++) {
            total_triangles += scene.meshes[i].triangle_count;
            total_bvh_nodes += scene.meshes[i].bvh.node_count;
        }

        gpuErrchk(cudaMalloc(&t_scene.meshes,   sizeof(Mesh)     * scene.counts.meshes))
        gpuErrchk(cudaMalloc(&d_triangles  ,    sizeof(Triangle) * total_triangles))
        gpuErrchk(cudaMalloc(&d_mesh_bvh_nodes, sizeof(BVHNode)  * total_bvh_nodes))

        Mesh d_mesh;
        Mesh *mesh = scene.meshes;
        Mesh *d_mehses = t_scene.meshes;
        Triangle *triangles = d_triangles;
        BVHNode *nodes = d_mesh_bvh_nodes;
        for (u32 i = 0; i < scene.counts.meshes; i++, mesh++) {
            uploadN(mesh->bvh.nodes, nodes, mesh->bvh.node_count)
            uploadN(mesh->triangles, triangles, mesh->triangle_count)

            d_mesh = *mesh;
            d_mesh.triangles = triangles;
            d_mesh.bvh.nodes = nodes;
            uploadN(&d_mesh, d_mehses, 1)
            d_mehses++;

            nodes     += mesh->bvh.node_count;
            triangles += mesh->triangle_count;
        }
    }

    if (scene.counts.textures) {
        u32 total_mip_count = 0;
        u32 total_texel_quads_count = 0;
        Texture *texture = scene.textures;
        for (u32 i = 0; i < scene.counts.textures; i++, texture++) {
            total_mip_count += texture->mip_count;
            TextureMip *mip = texture->mips;
            for (u32 m = 0; m < texture->mip_count; m++, mip++)
                total_texel_quads_count += (mip->width + 1) * (mip->height + 1);
        }
        gpuErrchk(cudaMalloc(&t_scene.textures, sizeof(Texture)    * scene.counts.textures))
        gpuErrchk(cudaMalloc(&d_texture_mips,   sizeof(TextureMip) * total_mip_count))
        gpuErrchk(cudaMalloc(&d_texel_quads,    sizeof(TexelQuad)  * total_texel_quads_count))

        TexelQuad *d_quads = d_texel_quads;
        TextureMip *d_mips = d_texture_mips;
        Texture *d_textures = t_scene.textures;
        Texture d_texture;
        texture = scene.textures;
        for (u32 i = 0; i < scene.counts.textures; i++, texture++) {
            d_texture = *texture;
            d_texture.mips = d_mips;
            uploadN(&d_texture, d_textures, 1)
            d_textures++;

            for (u32 m = 0; m < texture->mip_count; m++) {
                TextureMip mip = texture->mips[m];
                u32 quad_count = (mip.width + 1) * (mip.height + 1);
                uploadN( mip.texel_quads, d_quads, quad_count)

                mip.texel_quads = d_quads;
                uploadN(&mip, d_mips, 1)
                d_quads += quad_count;
                d_mips++;
            }
        }
    }

    uploadConstant(&t_scene, d_scene)

    optix_renderer.init(scene, t_scene);
    // optix_renderer.init(camera);
}
