#pragma once

#include "../core/transform.h"
#include "../scene/light.h"
#include "../scene/camera.h"
#include "../scene/material.h"
#include "../core/texture.h"


struct RenderData {
    RayTracerSettings   settings;
    CameraRayProjection projection;
    SceneCountsData     scene_counts;
    Dimensions          dim;
    u32*                content;
};

struct OptixGlobals {
    RenderData render_data;
    Geometry *geometries;
    Material *materials;
    Texture *textures;
    Light *lights;
    OptixTraversableHandle world;
};

struct RayGenData {
};

#define GEOM_HAS_NORMALS 1
#define GEOM_HAS_UVS 2

struct GeomData {
    struct { u32 ids[3]; } *indices;
    vec3 *vertices;
    vec3 *normals;
    vec2 *uvs;
    // Color color;
    // u32 vertex_count;
    // u32 index_count;
    GeometryType type;
    u8 flags;
};

struct CustomGeomData {
    GeometryType type;
};