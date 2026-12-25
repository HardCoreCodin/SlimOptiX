#include <owl/owl_device.h>

#include "optix_shared_host_device.h"
#include "renderer_cuda.h"

__constant__ OptixGlobals optixLaunchParams;


OPTIX_RAYGEN_PROGRAM(renderTestFrame)()
{
    uint3 ids = optixGetLaunchIndex();

    const Dimensions &dim = optixLaunchParams.render_data.dim;
    const CameraRayProjection &projection = optixLaunchParams.render_data.projection;
    const RayTracerSettings &settings = optixLaunchParams.render_data.settings;
    u32* content = optixLaunchParams.render_data.content;

    if (ids.x >= dim.width) return;
    if (ids.y >= dim.height) return;

    // // compute rgba values for a simple test pattern
    // uint32_t r = ids.x & 0xff;
    // uint32_t g = ids.y & 0xff;
    // uint32_t b = (ids.x + ids.y) & 0xff;
    // uint32_t a = 0xff;
    //
    // content[dim.width * ids.y + ids.x]
    //   = (r << 0)
    //   | (g << 8)
    //   | (b << 16)
    //   | (a << 24);
    d_render(optixLaunchParams.scene, settings, projection, dim, content, (i32)ids.x, (i32)ids.y);
}

