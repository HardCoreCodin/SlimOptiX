#pragma once

#include "./optix_shared_host_device.h"

// i.e., embed_ptx(renderer_optix.cu) -> char renderer_optix_ptx[]
extern "C" char renderer_optix_ptx[];

#include <vector>
#include <random>

namespace renderer_optix {
    using namespace owl::common;

    OWLContext      owl = 0;
    OWLModule       mod;
    OWLRayGen       rg = 0;
    OWLLaunchParams lp = 0;
    /* the OWL geometry type for the geometries we're using (right now
       only a single one */
    OWLGeomType     spheresGT = 0;
    OWLGroup        blas = 0, tlas = 0;
    OWLBuffer       accumBuffer = 0;

    OWLGeom metalSpheresGeom, lambertianSpheresGeom, dielectricSpheresGeom;

    /*! counts how many frames have been accumulated already, so will
      get reset to 0 every time the camera or other render settings
      change - and, since the spheres move, in every frame. */
    int accumID = 0;
    /*! running frame counter that never gets reset, so each frame can
      use a new set of random numbers */
    int frameID = 0;

    // // inputs for cuda kernel that'll interpolate materials (glass all
    // // has same IOR, nothing to animate)
    Metal *d_metalMaterials[2] = { 0,0 };
    Lambertian *d_lambertianMaterials[2] = { 0,0 };

    OWLBuffer metalMaterialsBuffer;
    OWLBuffer lambertianMaterialsBuffer;
    OWLBuffer dielectricMaterialsBuffer;

    OWLBuffer metalSpheresBuffer;
    OWLBuffer lambertianSpheresBuffer;
    OWLBuffer dielectricSpheresBuffer;

    int metalSpheresCount;
    int lambertianSpheresCount;
    int dielectricSpheresCount;

    owl::vec2i    fbSize { 0 };

    // cudaGraphicsResource_t cuDisplayTexture { 0 };
    uint32_t *fbPointer { nullptr };

    owl::vec2i lastMousePos = { -1,-1 };

    void buildPipeline() {
        owl = owlContextCreate(nullptr,1);
        assert(owl && "could not create context");
        // ##################################################################
        // for this sample we go back to single ray type; the Pete Shirley
        // RTOW scene doesn't have lights...
        // ##################################################################
        owlContextSetRayTypeCount(owl,1);

        mod = owlModuleCreate(owl, renderer_optix_ptx);
        assert(mod && "could not create module");

        OWLVarDecl rgVars[] = {
          // empty for now; we moved all data to optixGlobals
          { nullptr },
        };
        rg  = owlRayGenCreate(owl,mod,"renderFrame",sizeof(RayGenData),rgVars,-1);
        assert(rg && "could not create raygen");

        // ------------------------------------------------------------------
        std::cout << "- creating LaunchParams object to set optixGlobals...\n";
        OWLVarDecl lpVars[] = {
          // ------------------------------------------------------------------
          { "fb.size",
            OWL_INT2,
            OWL_OFFSETOF(OptixGlobals,frameBuffer.size) },
          // ------------------------------------------------------------------
          { "fb.color",
            OWL_RAW_POINTER,
            OWL_OFFSETOF(OptixGlobals,frameBuffer.color) },
          // ------------------------------------------------------------------
          { "fb.accum",
            OWL_BUFPTR,
            OWL_OFFSETOF(OptixGlobals,frameBuffer.accum) },
          // ------------------------------------------------------------------
          { "camera.position",
            OWL_FLOAT3,
            OWL_OFFSETOF(OptixGlobals,camera.position) },
          { "camera.dir_00",
            OWL_FLOAT3,
            OWL_OFFSETOF(OptixGlobals,camera.dir_00) },
          { "camera.dir_du",
            OWL_FLOAT3,
            OWL_OFFSETOF(OptixGlobals,camera.dir_du) },
          { "camera.dir_dv",
            OWL_FLOAT3,
            OWL_OFFSETOF(OptixGlobals,camera.dir_dv) },
          // ------------------------------------------------------------------
          { "world",
            OWL_GROUP,
            OWL_OFFSETOF(OptixGlobals,world) },
          // ------------------------------------------------------------------
          // delta: add some frame ID
          { "accumID",
            OWL_INT,
            OWL_OFFSETOF(OptixGlobals,frameBuffer.accumID) },
          { "frameID",
            OWL_INT,
            OWL_OFFSETOF(OptixGlobals,frameBuffer.frameID) },
          // ------------------------------------------------------------------
          { "settings",   OWL_USER_TYPE(RayTracerSettings), OWL_OFFSETOF(OptixGlobals, settings) },
          { "projection", OWL_USER_TYPE(CameraRayProjection), OWL_OFFSETOF(OptixGlobals, projection) },
          { "scene",      OWL_USER_TYPE(SceneData), OWL_OFFSETOF(OptixGlobals, scene) },
          { "canvas",     OWL_USER_TYPE(CanvasData), OWL_OFFSETOF(OptixGlobals, canvas) },
          // ------------------------------------------------------------------
          { nullptr },
        };

        lp  = owlParamsCreate(owl,sizeof(OptixGlobals),lpVars,-1);
        assert(lp && "could not create launch params");

        // ------------------------------------------------------------------
        OWLVarDecl gtVars[] = {
          { "spheres",
            OWL_BUFPTR,
            OWL_OFFSETOF(SpheresGeomData,spheres) },
          { "materialsData",
            OWL_BUFPTR,
            OWL_OFFSETOF(SpheresGeomData,materialsData) },
          { "materialType",
            OWL_INT,
            OWL_OFFSETOF(SpheresGeomData,materialType) },
          { nullptr },
        };
        spheresGT = owlGeomTypeCreate(owl,OWL_GEOM_USER,
                                      sizeof(SpheresGeomData),
                                      gtVars,-1);
        assert(spheresGT && "could not create geometry type");

        // ------------------------------------------------------------------
        std::cout << "- setting CH program on geom type...\n";
        // ##################################################################
        // Delta from last sample: set CH and AH program(s) for different
        // ray types
        // ##################################################################

        // in this sample we only trace one type of ray, and need only CH
        // program
        owlGeomTypeSetClosestHit(spheresGT,
                                 /* ray type */0,
                                 /* module where to look for code*/mod,
                                 /* entry point */"Spheres_CH");

        // Delta from prev sample: set intersection and bounds program(s) */
        owlGeomTypeSetBoundsProg(spheresGT,
                                 /* module where to look for code*/mod,
                                 /* entry point */"Spheres_Bounds");
        // Delta from prev sample: set intersection and bounds program(s) */
        owlGeomTypeSetIntersectProg(spheresGT,
                                    /* ray type */0,
                                    /* module where to look for code*/mod,
                                    /* entry point */"Spheres_Intersect");

        /* ****************************************************************** */
        // important: this is where we build the actual programs and
        // pipeline; after all the types and programs have been defined, but
        // before we build actual geometries or accels with them
        /* ****************************************************************** */
        // ------------------------------------------------------------------
        owlBuildPrograms(owl);
        owlBuildPipeline(owl);
    }

    inline float rnd()
    {
        static std::mt19937 gen(0); //Standard mersenne_twister_engine seeded with rd()
        static std::uniform_real_distribution<float> dis(0.f, 1.f);
        return dis(gen);
    }

    inline vec3f rnd3f() { return vec3f(rnd(),rnd(),rnd()); }


    void buildSceneGeometry() {
        // ==================================================================
        // set up some host-side containers to store the data we generate
        // ==================================================================
        /* for metal and lambertian we create two different configurations,
           and will then later interpolate between them using a cuda
           kernel */
        std::vector<Metal>       metalMaterials[2];
        std::vector<Sphere>      metalSpheres;
        std::vector<Lambertian>  lambertianMaterials[2];
        std::vector<Sphere>      lambertianSpheres;
        std::vector<Dielectric>  dielectricMaterials;
        std::vector<Sphere>      dielectricSpheres;

        // ==================================================================
        // let's generate the acutal scene - this is largely stolen from
        // Pete Shirley's RTOW scene
        // ==================================================================
        lambertianSpheres.push_back(Sphere{vec3f(0.f, -1000.0f, -1.f), 1000.f});
        lambertianMaterials[0].push_back(Lambertian{vec3f(0.5f, 0.5f, 0.5f)});
        lambertianMaterials[1].push_back(Lambertian{vec3f(0.5f, 0.5f, 0.5f)});

        for (int a = -11; a < 11; a++) {
            for (int b = -11; b < 11; b++) {
                float choose_mat = rnd();
                vec3f center(a + rnd(), 0.2f, b + rnd());
                if (choose_mat < .5 ) {
                  lambertianSpheres.push_back(Sphere{center, 0.2f});
                  lambertianMaterials[0].push_back(Lambertian{rnd3f()*rnd3f()});
                  lambertianMaterials[1].push_back(Lambertian{rnd3f()*rnd3f()});
                } else if (choose_mat < .9 ) {
                  metalSpheres.push_back(Sphere{center, 0.2f});
                  metalMaterials[0].push_back(Metal{0.5f*(1.f+rnd3f()),0.5f*rnd()});
                  metalMaterials[1].push_back(Metal{0.5f*(1.f+rnd3f()),0.5f*rnd()});
                } else {
                  dielectricSpheres.push_back(Sphere{center, 0.2f});
                  dielectricMaterials.push_back(Dielectric{1.5f});
                }
            }
        }
        dielectricSpheres.push_back(Sphere{vec3f(0.f, 1.f, 0.f), 1.f});
        dielectricMaterials.push_back(Dielectric{1.5f});
        lambertianSpheres.push_back(Sphere{vec3f(-4.f,1.f, 0.f), 1.f});
        lambertianMaterials[0].push_back(Lambertian{vec3f(0.4f, 0.2f, 0.1f)});
        lambertianMaterials[1].push_back(Lambertian{vec3f(0.4f, 0.2f, 0.1f)});
        metalSpheres.push_back(Sphere{vec3f(4.f, 1.f, 0.f), 1.f});
        metalMaterials[0].push_back(Metal{vec3f(0.7f, 0.6f, 0.5f), 0.0f});
        metalMaterials[1].push_back(Metal{vec3f(0.7f, 0.6f, 0.5f), 0.0f});

        // ----------- good-ole-cuda! -----------
        metalSpheresCount      = metalSpheres.size();
        lambertianSpheresCount = lambertianSpheres.size();
        dielectricSpheresCount = dielectricSpheres.size();
        for (int i=0;i<2;i++) {
            cudaMalloc(&d_metalMaterials[i],
                       metalMaterials[i].size()*sizeof(Metal));
            cudaMemcpy(d_metalMaterials[i],metalMaterials[i].data(),
                       metalMaterials[i].size()*sizeof(Metal),
                       cudaMemcpyDefault);

            cudaMalloc(&d_lambertianMaterials[i],
                       lambertianMaterials[i].size()*sizeof(Lambertian));
            cudaMemcpy(d_lambertianMaterials[i],lambertianMaterials[i].data(),
                       lambertianMaterials[i].size()*sizeof(Lambertian),
                       cudaMemcpyDefault);
        }
        // ==================================================================
        // now declare all that to OWL
        // ==================================================================

        // ----------- metal -----------
        metalMaterialsBuffer = owlDeviceBufferCreate(owl,OWL_USER_TYPE(Metal),  metalSpheresCount, nullptr);
        metalSpheresBuffer   = owlDeviceBufferCreate(owl,OWL_USER_TYPE(Sphere), metalSpheresCount, metalSpheres.data());
        metalSpheresGeom     = owlGeomCreate(owl,spheresGT);
        owlGeomSetPrimCount(metalSpheresGeom,metalSpheresCount);
        owlGeomSet1i(metalSpheresGeom,"materialType", (int)METAL);
        owlGeomSetBuffer(metalSpheresGeom,"materialsData", metalMaterialsBuffer);
        owlGeomSetBuffer(metalSpheresGeom,"spheres", metalSpheresBuffer);

        // ----------- lambertian -----------
        lambertianMaterialsBuffer = owlDeviceBufferCreate(owl,OWL_USER_TYPE(Lambertian), lambertianSpheresCount, nullptr);
        lambertianSpheresBuffer   = owlDeviceBufferCreate(owl,OWL_USER_TYPE(Sphere),     lambertianSpheresCount, lambertianSpheres.data());
        lambertianSpheresGeom     = owlGeomCreate(owl,spheresGT);
        owlGeomSetPrimCount(lambertianSpheresGeom, lambertianSpheresCount);
        owlGeomSet1i(lambertianSpheresGeom,"materialType", (int)LAMBERTIAN);
        owlGeomSetBuffer(lambertianSpheresGeom,"materialsData", lambertianMaterialsBuffer);
        owlGeomSetBuffer(lambertianSpheresGeom,"spheres", lambertianSpheresBuffer);

        // ----------- dielectric -----------
        dielectricMaterialsBuffer = owlDeviceBufferCreate(owl,OWL_USER_TYPE(Dielectric), dielectricSpheresCount, dielectricMaterials.data());
        dielectricSpheresBuffer   = owlDeviceBufferCreate(owl,OWL_USER_TYPE(Sphere),     dielectricSpheresCount, dielectricSpheres.data());
        dielectricSpheresGeom     = owlGeomCreate(owl,spheresGT);
        owlGeomSetPrimCount(dielectricSpheresGeom, dielectricSpheresCount);
        owlGeomSet1i(dielectricSpheresGeom,"materialType", (int)DIELECTRIC);
        owlGeomSetBuffer(dielectricSpheresGeom,"materialsData", dielectricMaterialsBuffer);
        owlGeomSetBuffer(dielectricSpheresGeom,"spheres", dielectricSpheresBuffer);

        std::vector<OWLGeom> geoms = {
          lambertianSpheresGeom,
          dielectricSpheresGeom,
          metalSpheresGeom
        };
        // ------------------------------------------------------------------
        blas = owlUserGeomGroupCreate(owl,geoms.size(),geoms.data());//,OPTIX_BUILD_FLAG_ALLOW_UPDATE);
        assert(blas && "could not create bottom level accel struct group");
        // ------------------------------------------------------------------
        owlGroupBuildAccel(blas);

        tlas = owlInstanceGroupCreate(owl, 1, &blas,
                                      // no instance IDs
                                      nullptr,
                                      // no instance transforms
                                      nullptr);
        // ,OWL_MATRIX_FORMAT_OWL,
        //                               OPTIX_BUILD_FLAG_ALLOW_UPDATE);
        assert(tlas && "could not create instance/top level accel struct group");

        // ------------------------------------------------------------------
        std::cout << "- build the instance group's accel (the tlas)...\n";
        owlGroupBuildAccel(tlas);

        // ------------------------------------------------------------------
        std::cout << "- building SBT (all program data set, all groups built)...\n";
        owlBuildSBT(owl);
    }

    void init() {
        buildPipeline();
        buildSceneGeometry();
    }

    void destroy() {
      owlParamsRelease(lp);
      owlRayGenRelease(rg);
      owlModuleRelease(mod);
      for (int i=0;i<2;i++) {
        cudaFree(d_metalMaterials[i]);
        cudaFree(d_lambertianMaterials[i]);
      }
      owlContextDestroy(owl);
    }

    void resize(f32 new_width, f32 new_height)
    {
        if (!accumBuffer)
            accumBuffer = owlDeviceBufferCreate(owl,OWL_FLOAT3,new_width*new_height,nullptr);
        else
            owlBufferResize(accumBuffer,new_width*new_height);
        // the accum buffer content is no longer valid after a resize, so
        // restart accumulation
        accumID = 0;
    }

    void render(const RayTracerSettings &settings, const CameraRayProjection &projection, SceneData &scene, CanvasData &canvas) {
        if (!accumBuffer)
          // we haven't been properly resized yet...
            return;
        int thisFrameID = accumID++;
        fbSize.x = canvas.dimensions.f_width;
        fbSize.y = canvas.dimensions.f_height;

        owlParamsSet2i(lp,"fb.size",fbSize.x,fbSize.y);
        owlParamsSetPointer(lp,"fb.color",fbPointer);
        owlParamsSetBuffer(lp,"fb.accum",accumBuffer);
        owlParamsSet1i(lp,"accumID",thisFrameID);
        owlParamsSetRaw(lp, "settings", &settings);
        owlParamsSetRaw(lp, "projection", &projection);
        owlParamsSetRaw(lp, "scene", &scene);
        owlParamsSetRaw(lp, "canvas", &canvas);

        owlParamsSetGroup(lp,"world",tlas);

        // owlParamsSet3f(lp,"camera.position",
        //                camera.lens.center.x,
        //                camera.lens.center.y,
        //                camera.lens.center.z);
        // owlParamsSet3f(lp,"camera.dir_00",
        //                camera.focalPlane.lower_left.x,
        //                camera.focalPlane.lower_left.y,
        //                camera.focalPlane.lower_left.z);
        // owlParamsSet3f(lp,"camera.dir_du",
        //                camera.focalPlane.horizontal.x,
        //                camera.focalPlane.horizontal.y,
        //                camera.focalPlane.horizontal.z);
        // owlParamsSet3f(lp,"camera.dir_dv",
        //                camera.focalPlane.vertical.x,
        //                camera.focalPlane.vertical.y,
        //                camera.focalPlane.vertical.z);
        // ------------------------------------------------------------------
        owlLaunch2D(rg,fbSize.x,fbSize.y,lp);
    }

// inline __device__ float lerp_l(float f, float a, float b)
// { return (1.f-f)*a + f*b; }
//
// inline __device__ vec3f lerp_l(float f, vec3f a, vec3f b)
// { //return (1.f-f)*a + f*b;
//   return vec3f(lerp_l(f,a.x,b.x),
//                lerp_l(f,a.y,b.y),
//                lerp_l(f,a.z,b.z));
// }

// __global__ void animateMetalMaterials(float globalTime,
//                                       Metal *out,
//                                       Metal *in0,
//                                       Metal *in1,
//                                       int N)
// {
//   int tid = threadIdx.x+blockIdx.x*blockDim.x;
//   if (tid >= N) return;
//
//   RNG rng(13,tid);
//   float t0 = rng();
//   float dt = (.5f+.5f*rng());
//   float t = t0 + globalTime * dt;
//   float f = .5f*(cos(8.f*t)+1.f);
//
//   out[tid].fuzz = lerp_l(f,in0[tid].fuzz,in1[tid].fuzz);
//   out[tid].albedo = lerp_l(f,in0[tid].albedo,in1[tid].albedo);
// }
};