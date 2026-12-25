#pragma once

#include <cuda_runtime.h>
#include <owl/owl.h>
#include "./optix_shared_host_device.h"

extern "C"       uint8_t  renderer_optix_optixir[];
extern "C" const uint32_t renderer_optix_optixir_length;

struct OptiXRenderer {
    OWLContext      owl = 0;
    OWLModule       mod;
    OWLRayGen       rg = 0;
    OWLLaunchParams lp = 0;

    void init(const SceneData &scene) {
        owl = owlContextCreate(nullptr,1);
        assert(owl && "could not create context");

        mod = owlModuleCreateFromIR(owl, renderer_optix_optixir, renderer_optix_optixir_length);
        assert(mod && "could not create module");

        OWLVarDecl rgVars[] = { { nullptr } };
        OWLVarDecl lpVars[] = {
            { "render_data",OWL_USER_TYPE(RenderData),OWL_OFFSETOF(OptixGlobals, render_data) },
            { "scene"      ,OWL_USER_TYPE(SceneData),OWL_OFFSETOF(OptixGlobals, scene) },
            { nullptr }
        };

        rg  = owlRayGenCreate(owl,mod,"renderTestFrame", 0, rgVars, -1);
        assert(rg && "could not create raygen");

        lp  = owlParamsCreate(owl,sizeof(OptixGlobals), lpVars,-1);
        assert(lp && "could not create launch params");

        owlBuildPrograms(owl);
        owlBuildPipeline(owl);
        owlBuildSBT(owl);

        owlParamsSetRaw(lp,"scene", &scene);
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
};