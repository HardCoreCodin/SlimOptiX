#pragma once

#include "../scene/scene.h"


struct RenderData {
    RayTracerSettings   settings;
    CameraRayProjection projection;
    Dimensions          dim;
    u32*                content;
};

struct OptixGlobals {
    RenderData render_data;
    SceneData  scene;
};

struct RayGenData {
};
