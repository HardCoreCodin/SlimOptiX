#pragma once

//#include "../slim/scene/scene.h"
//#include "../slim/math/utils.h"

#include "./embree/include/embree4/rtcore_geometry.h"
#include "./embree/include/embree4/rtcore_builder.h"
#include "./embree/common/math/bbox.h"

//#include <vector>
//#include <queue>

/* include embree API */
#include "./embree/include/embree4/rtcore.h"
#include "./embree/include/embree4/rtcore_geometry.h"
#include "./embree/include/embree4/rtcore_builder.h"
#include "./embree/common/math/bbox.h"
#include "./embree/common/sys/vector.h"

RTC_NAMESPACE_USE
#include "./embree/kernels/config.h"

namespace embree
{
#define GET_FUNCTION_POINTER(f) f

    extern "C" RTCDevice g_device;
    RTCScene g_scene  = nullptr;

    /* This function is called by the builder to signal progress and to
     * report memory consumption. */
    bool memoryMonitor(void* userPtr, size_t bytes, bool post) {
        return true;
    }

    bool buildProgress (void* userPtr, double f) {
        return true;
    }

    void splitPrimitive (const RTCBuildPrimitive* prim, unsigned int dim, float pos, RTCBounds* lprim, RTCBounds* rprim, void* userPtr)
    {
        *(BBox3fa*) lprim = *(BBox3fa*) prim;
        *(BBox3fa*) rprim = *(BBox3fa*) prim;
        (&lprim->upper_x)[dim] = pos;
        (&rprim->lower_x)[dim] = pos;
    }

    struct Node
    {
        virtual float sah() = 0;
    };

    struct InnerNode : public Node
    {
        BBox3fa bounds[2];
        Node* children[2];

        InnerNode() {
            bounds[0] = bounds[1] = empty;
            children[0] = children[1] = nullptr;
        }

        float sah() {
            return 1.0f + (
                              area(bounds[0]) * children[0]->sah()
                              +
                              area(bounds[1]) * children[1]->sah()
                          )
                          /
                          area(merge(bounds[0],bounds[1]));
        }

        static void* create (RTCThreadLocalAllocator alloc, unsigned int numChildren, void* userPtr)
        {
            assert(numChildren == 2);
            void* ptr = rtcThreadLocalAlloc(alloc,sizeof(InnerNode),16);
            return (void*) new (ptr) InnerNode;
        }

        static void setChildren (void* nodePtr, void** childPtr, unsigned int numChildren, void* userPtr)
        {
            assert(numChildren == 2);
            ((InnerNode*)nodePtr)->children[0] = (Node*) childPtr[0];
            ((InnerNode*)nodePtr)->children[1] = (Node*) childPtr[1];
        }

        static void setBounds(void* nodePtr, const RTCBounds** bounds, unsigned int numChildren, void* userPtr)
        {
            assert(numChildren == 2);
            ((InnerNode*)nodePtr)->bounds[0] = *(const BBox3fa*) bounds[0];
            ((InnerNode*)nodePtr)->bounds[1] = *(const BBox3fa*) bounds[1];
        }
    };

    struct LeafNode : public Node
    {
        unsigned id;
        BBox3fa bounds;

        LeafNode (unsigned id, const BBox3fa& bounds)
            : id(id), bounds(bounds) {}

        float sah() {
            return 1.0f;
        }

        static void* create(RTCThreadLocalAllocator alloc, const RTCBuildPrimitive* prims, size_t numPrims, void* userPtr)
        {
            assert(numPrims == 1);
            void* ptr = rtcThreadLocalAlloc(alloc,sizeof(LeafNode),16);
            return (void*) new (ptr) LeafNode(prims->primID,*(BBox3fa*)prims);
        }
    };

    void build(RTCBuildQuality quality, avector<RTCBuildPrimitive>& prims_i, char* cfg, size_t extraSpace = 0)
    {
        rtcSetDeviceMemoryMonitorFunction(g_device,memoryMonitor,nullptr);

        RTCBVH bvh = rtcNewBVH(g_device);

        avector<RTCBuildPrimitive> prims;
        prims.reserve(prims_i.size()+extraSpace);
        prims.resize(prims_i.size());

        /* settings for BVH build */
        RTCBuildArguments arguments = rtcDefaultBuildArguments();
        arguments.byteSize = sizeof(arguments);
        arguments.buildFlags = RTC_BUILD_FLAG_DYNAMIC;
        arguments.buildQuality = quality;
        arguments.maxBranchingFactor = 2;
        arguments.maxDepth = 1024;
        arguments.sahBlockSize = 1;
        arguments.minLeafSize = 1;
        arguments.maxLeafSize = 1;
        arguments.traversalCost = 1.0f;
        arguments.intersectionCost = 1.0f;
        arguments.bvh = bvh;
        arguments.primitives = prims.data();
        arguments.primitiveCount = prims.size();
        arguments.primitiveArrayCapacity = prims.capacity();
        arguments.createNode = InnerNode::create;
        arguments.setNodeChildren = InnerNode::setChildren;
        arguments.setNodeBounds = InnerNode::setBounds;
        arguments.createLeaf = LeafNode::create;
        arguments.splitPrimitive = splitPrimitive;
        arguments.buildProgress = buildProgress;
        arguments.userPtr = nullptr;

        for (size_t i=0; i<10; i++)
        {
            /* we recreate the prims array here, as the builders modify this array */
            for (size_t j=0; j<prims.size(); j++) prims[j] = prims_i[j];

            std::cout << "iteration " << i << ": building BVH over " << prims.size() << " primitives, " << std::flush;
            double t0 = getSeconds();
            Node* root = (Node*) rtcBuildBVH(&arguments);
            double t1 = getSeconds();
            const float sah = root ? root->sah() : 0.0f;
            std::cout << 1000.0f*(t1-t0) << "ms, " << 1E-6*double(prims.size())/(t1-t0) << " Mprims/s, sah = " << sah << " [DONE]" << std::endl;
        }

        rtcReleaseBVH(bvh);
    }

    /* called by the C++ code for initialization */
    extern "C" void device_init (char* cfg)
    {
        /* create random bounding boxes */
        const size_t N = 2300000;
        const size_t extraSpace = 1000000;
        avector<RTCBuildPrimitive> prims;
        prims.resize(N);
        for (size_t i=0; i<N; i++)
        {
            const float x = float(drand48());
            const float y = float(drand48());
            const float z = float(drand48());
            const Vec3fa p = 1000.0f*Vec3fa(x,y,z);
            const BBox3fa b = BBox3fa(p,p+Vec3fa(1.0f));

            RTCBuildPrimitive prim;
            prim.lower_x = b.lower.x;
            prim.lower_y = b.lower.y;
            prim.lower_z = b.lower.z;
            prim.geomID = 0;
            prim.upper_x = b.upper.x;
            prim.upper_y = b.upper.y;
            prim.upper_z = b.upper.z;
            prim.primID = (unsigned) i;
            prims[i] = prim;
        }

        std::cout << "Low quality BVH build:" << std::endl;
        build(RTC_BUILD_QUALITY_LOW,prims,cfg);

        std::cout << "Normal quality BVH build:" << std::endl;
        build(RTC_BUILD_QUALITY_MEDIUM,prims,cfg);

        std::cout << "High quality BVH build:" << std::endl;
        build(RTC_BUILD_QUALITY_HIGH,prims,cfg,extraSpace);
    }
//
//    void renderFrameStandard (int* pixels,
//                              const unsigned int width,
//                              const unsigned int height,
//                              const float time,
//                              const ISPCCamera& camera)
//    {
//    }
//
//    /* called by the C++ code to render */
//    extern "C" void device_render (int* pixels,
//                                   const int width,
//                                   const int height,
//                                   const float time,
//                                   const ISPCCamera& camera)
//    {
//    }
//
//    /* called by the C++ code for cleanup */
//    extern "C" void device_cleanup () {
//    }
}

//namespace MyTest {
//    using namespace std;
//
//    struct InstancedMesh {
//        BVH *bvh;
//        vector<size_t> instances;
//        vector<size_t> splitRoots;
//        vector<size_t> histogram;
//    };
//
//    struct SplitCandidate {
//        size_t instanced_mesh_index;
//        size_t node_index;
//        float score;
//
//        SplitCandidate() = default;
//
//        SplitCandidate(size_t instanced_mesh_index, size_t node_index) :
//            instanced_mesh_index{instanced_mesh_index}, node_index{node_index}, score{0.0f} {}
//
//        float calcSurfaceAreaChildrenRatio(vector<InstancedMesh> meshesThatAreInstanced, size_t node_child_count) {
//            InstancedMesh &mesh{meshesThatAreInstanced[instanced_mesh_index]};
//            BVHNode &node{mesh.bvh->nodes[node_index]};
//
//            float children_area = 0.0f;
//            for (size_t i = 0; i < node_child_count; i++)
//                children_area += mesh.bvh->nodes[node.first_index + i].aabb.area();
//
//            return node.aabb.area() / children_area;
//        }
//
//        bool operator<(const SplitCandidate &rhs) const  {
//            return score < rhs.score;
//        }
//    };
////
////    typedef vector<InstancedMesh> MeshesThatAreInstanced;
////    bool cmp(const InstancedMesh &lhs, const InstancedMesh &rhs) {
////        return lhs.instances.size() < rhs.instances.size();
////    }
////
////    typedef priority_queue<InstancedMesh, vector<InstancedMesh>, decltype(cmp)> PriorityStack;
//    using PriorityStack = priority_queue<SplitCandidate, vector<SplitCandidate>, less<>>;
//
//    void doit(const Scene &scene,
//              size_t memoryAvailableForWasting,
//              size_t minimum_mesh_instance_count = 1,
//              size_t node_child_count = 2)
//    {
//        vector<InstancedMesh> meshesThatAreInstanced;
//        meshesThatAreInstanced.reserve(scene.counts.meshes);
//
//        { // Setup:
//            for (u32 m = 0; m < scene.counts.meshes; m++) {
//                InstancedMesh mesh{&scene.meshes->bvh};
//
//                for (u32 g = 0; g < scene.counts.geometries; g++)
//                    if (scene.geometries[g].type == GeometryType_Mesh &&
//                        scene.geometries[g].id == m)
//                        mesh.instances.push_back(g);
//
//                if (mesh.instances.size() >= minimum_mesh_instance_count) {
//                    mesh.histogram.resize(mesh.bvh->node_count);
//
//                    //
//
//                    meshesThatAreInstanced.push_back(mesh);
//                }
//            }
//        }
//
//        { // Process:
//            PriorityStack stack;
//
//            { // Prime stack with potential candidates
//                size_t instanced_mesh_index = 0;
//                constexpr size_t root_node_index = 0;
//                for (auto &mesh : meshesThatAreInstanced)
//                {
//                    SplitCandidate candidate{instanced_mesh_index, root_node_index};
//                    const float ratio = candidate.calcSurfaceAreaChildrenRatio(meshesThatAreInstanced, node_child_count);
//                    if (ratio > 1.f) // splitting is just worse
//                        stack.push(candidate);
//                    else
//                        mesh.splitRoots.push_back(root_node_index);
//
//                    instanced_mesh_index++;
//                }
//            }
//
//            // probably forward matrix, inverse matrix, pointer to BLAS, instance ID, some other flags
//            // we can determine what it is experimentally
//            constexpr auto SomeMemoryBoundOnCostOfAddingOneMoreBLAS = 48+48+4+8+4;
//            auto splitCountBudget = memoryAvailableForWasting / SomeMemoryBoundOnCostOfAddingOneMoreBLAS;
//            while (!stack.empty())
//            {
//                const auto el = stack.top();
//                stack.pop();
//                InstancedMesh &mesh{meshesThatAreInstanced[el.instanced_mesh_index]};
//                size_t instanceCount = mesh.instances.size();
//                if (instanceCount > splitCountBudget) // too many instances
//                {
//                    mesh.splitRoots.push_back(el.node_index);
//                    continue;
//                }
//
//                splitCountBudget -= instanceCount;
//
//                auto &node{mesh.bvh->nodes[el.node_index]};
//                for (size_t i = 0; i < node_child_count; i++)
//                {
//                    size_t child_node_index = node.first_index + i;
//                    if (mesh.bvh->nodes[child_node_index].isLeaf())
//                        continue;
//
//                    SplitCandidate candidate{el.instanced_mesh_index, child_node_index};
//                    const float ratio = candidate.calcSurfaceAreaChildrenRatio(meshesThatAreInstanced, node_child_count);
//                    if (ratio > 1.f) // splitting is just worse
//                        stack.push(candidate);
//                    else
//                        mesh.splitRoots.push_back(child_node_index);
//                }
//            }
//        }
//    }
//}
