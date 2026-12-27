#pragma once

#include "../core/ray.h"

#define LIGHT_RADIUS_INTENSITY_FACTOR 64.0f
#define LIGHT_INTENSITY_RADIUS_FACTOR (1.0f / LIGHT_RADIUS_INTENSITY_FACTOR)

enum LightFlags {
    Light_None,

    Light_IsDirectional,
    Light_IsShadowing,
};

struct Light {
    Color color{White};
    Transform transform{};
    f32 intensity = 1.0f;
    u8 flags = Light_IsShadowing;

    INLINE_XPU bool isDirectional() const { return flags & Light_IsDirectional; }
    INLINE_XPU bool isPoint() const { return !(isDirectional()); }
};


struct SphereTracer {
    f32 b, c, t_near, t_far, t_max;

    INLINE_XPU bool trace(const vec3 &center, f32 radius, f32 one_over_radius, const vec3 &Ro, const vec3 &Rd, f32 &max_distance) {
        t_max = max_distance * one_over_radius;
        vec3 rc{(center - Ro) * one_over_radius};

        b = Rd.dot(rc);
        c = rc.squaredLength() - 1;
        f32 h = b*b - c;

        if (h >= 0) {
            h = sqrtf(h);
            t_near = b - h;
            t_far  = b + h;
            if (t_far > 0 && t_near < t_max) {
                max_distance = t_max * radius;
                return true;
            }
        }

        return false;
    }

    INLINE_XPU f32 integrateDensity() {
        f32 tn = Max(t_near, 0);
        f32 tf = Min(t_far, t_max);
        f32 tn2 = tn*tn;
        f32 tf2 = tf*tf;
        return (c*tn - b*tn2 + tn*tn2/3.0f - (
                c*tf - b*tf2 + tf*tf2/3.0f   ))
                * (3.0f / 4.0f);
    }
};


struct LightTracer : SphereTracer {
    XPU bool hitLight(const Light &light, Ray &ray, Ray &aux_ray, f32 hit_distance) {
        vec3 inv_scale = 1.0f / light.transform.scale;
        quat inv_rotation = light.transform.orientation.conjugate();
        aux_ray.reset(inv_scale * (inv_rotation * (ray.origin - light.transform.position)),
              inv_scale * (inv_rotation * ray.direction));

        aux_ray.pixel_coords = ray.pixel_coords;
        aux_ray.depth = ray.depth;
        aux_ray.direction = aux_ray.direction.normalized();
        vec3 internal_hit_position = inv_scale * (inv_rotation * ray.direction * hit_distance);
        hit_distance = (internal_hit_position - aux_ray.origin).length();

        const bool found = trace(
            {0.0f},
            light.intensity * LIGHT_INTENSITY_RADIUS_FACTOR,
            LIGHT_RADIUS_INTENSITY_FACTOR / light.intensity,
            aux_ray.origin,
            aux_ray.direction,
            hit_distance
        );
        return found;
    }
};
