#include "../slim/scene/selection.h"
#include "../slim/draw/selection.h"
#include "../slim/draw/bvh.h"
#include "../slim/app.h"

#include "./bvh_test.h"

struct ExampleApp : SlimApp {
    // Viewport:
    Camera camera{{-25 * DEG_TO_RAD, 0, 0}, {0, 7, -11}}, *cameras{&camera};
    CameraRayProjection projection;
    Canvas canvas;
    Viewport viewport{canvas, &camera};

    enum MesheID { Monkey, Dragon, Dog, MeshCount };
    Mesh meshes[MeshCount];
    char strings[MeshCount][100]{};
    String mesh_files[MeshCount] = {
        String::getFilePath("monkey.mesh",strings[Monkey],__FILE__),
        String::getFilePath("dragon.mesh",strings[Dragon],__FILE__),
        String::getFilePath("dog.mesh"   ,strings[Dog   ],__FILE__)
    };

    OrientationUsingQuaternion rot{0, -45 * DEG_TO_RAD, 0};
    Geometry monkey{{rot,{6, 4.5, 2}, 0.4f},
                    GeometryType_Mesh, 0,      Monkey};
    Geometry dragon{{{},{-2, 2, -3}},
                    GeometryType_Mesh, 0,      Dragon};
    Geometry dog   {{rot,{4, 2.1f, 3}, 0.8f},
                    GeometryType_Mesh, 0,   Dog};
    Geometry *geometries{&monkey};

    Scene scene{{3,1,0, 0,0, MeshCount},
                geometries, cameras, nullptr, nullptr, nullptr, nullptr, meshes, mesh_files};

    SceneTracer scene_tracer{scene.counts.geometries, scene.mesh_stack_size};
    Selection selection{scene, scene_tracer, projection};

    ExampleApp() {
        MyTest::doit(scene, 1000000);
    }

    void OnUpdate(f32 delta_time) override {
        projection.reset(camera, canvas.dimensions, canvas.antialias == SSAA);

        if (!mouse::is_captured) selection.manipulate(viewport);
        if (!controls::is_pressed::alt) viewport.updateNavigation(delta_time);
    }

    void OnRender() override {
        drawSceneBVH();
        if (controls::is_pressed::alt) drawSelection(selection, viewport, scene);
        canvas.drawToWindow();
    }

    void OnKeyChanged(u8 key, bool is_pressed) override {
        if (is_pressed) {
            if (key == 'X' || key == 'Z') {
                char inc = key == 'X' ? 1 : -1;
                if (controls::is_pressed::alt) {
                    if (!(inc == -1 && min_bvh_depth == 1)) {
                        min_bvh_depth += inc;
                        max_bvh_depth += inc;
                    }
                }
            }
        }
        Move &move = viewport.navigation.move;
        Turn &turn = viewport.navigation.turn;
        if (key == 'Q') turn.left     = is_pressed;
        if (key == 'E') turn.right    = is_pressed;
        if (key == 'R') move.up       = is_pressed;
        if (key == 'F') move.down     = is_pressed;
        if (key == 'W') move.forward  = is_pressed;
        if (key == 'S') move.backward = is_pressed;
        if (key == 'A') move.left     = is_pressed;
        if (key == 'D') move.right    = is_pressed;
    }
    void OnWindowResize(u16 width, u16 height) override {
        viewport.updateDimensions(width, height);
        canvas.dimensions.update(width, height);
    }
    void OnMouseButtonDown(mouse::Button &mouse_button) override {
        mouse::pos_raw_diff_x = mouse::pos_raw_diff_y = 0;
    }
    void OnMouseButtonDoubleClicked(mouse::Button &mouse_button) override {
        if (&mouse_button == &mouse::left_button) {
            mouse::is_captured = !mouse::is_captured;
            os::setCursorVisibility(!mouse::is_captured);
            os::setWindowCapture(    mouse::is_captured);
            OnMouseButtonDown(mouse_button);
        }
    }

    u16 min_bvh_depth = 0;
    u16 max_bvh_depth = 3;

    void drawSceneBVH() {
        static Box box;
        static AABB aabb;
        for (u32 i = 0; i < scene.counts.geometries; i++) {
            Geometry &geo{scene.geometries[i]};
            if (geo.type == GeometryType_Mesh) {
                drawBVH(meshes[geo.id].bvh, geo.transform, viewport,min_bvh_depth, max_bvh_depth);
            } else {
                aabb.max = geo.type == GeometryType_Tet ? TET_MAX : 1.0f;
                aabb.min = -aabb.max.x;
                if (geo.type == GeometryType_Quad) {
                    aabb.min.y = -EPS;
                    aabb.max.y = EPS;
                }
                box.vertices = aabb;
                drawBox(box, geo.transform, viewport, BrightYellow, 0.5f);
            }
        }
        drawBVH(scene.bvh, {}, viewport, 0, scene.bvh.height);
    }
};

SlimApp* createApp() {
    return (SlimApp*)new ExampleApp();
}