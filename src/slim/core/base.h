#pragma once

#include "defines.h"


INLINE_XPU f32 clampedValue(f32 value, f32 from, f32 to) {
    f32 mn = value < to ? value : to;
    return mn > from ? mn : from;
}

INLINE_XPU i32 clampedValue(i32 value, i32 from, i32 to) {
    i32 mn = value < to ? value : to;
    return mn > from ? mn : from;
}

INLINE_XPU f32 clampedValue(f32 value, f32 to) {
    return value < to ? value : to;
}

INLINE_XPU i32 clampedValue(i32 value, i32 to) {
    return value < to ? value : to;
}

INLINE_XPU f32 clampedValue(f32 value) {
    f32 mn = value < 1.0f ? value : 1.0f;
    return mn > 0.0f ? mn : 0.0f;
}

INLINE_XPU i32 clampedValue(i32 value) {
    i32 mn = value < 1 ? value : 1;
    return mn > 0 ? mn : 0;
}

INLINE_XPU f32 smoothStep(f32 from, f32 to, f32 t) {
    if (t <= from) return 0;
    if (t >= to) return 1;
    t = (t - from) / (to - from);
    return t * t * (3.0f - 2.0f * t);
}

INLINE_XPU f32 smoothStep(f32 t) {
    return smoothStep(0.0f, 1.0f, t);
}

INLINE_XPU f32 approach(f32 src, f32 trg, f32 diff) {
    f32 out;

    out = src + diff; if (trg > out) return out;
    out = src - diff; if (trg < out) return out;

    return trg;
}

template <typename T>
INLINE_XPU void swap(T *a, T *b) {
    T t = *a;
    *a = *b;
    *b = t;
}

INLINE_XPU bool isOnCheckerboard(f32 u, f32 v, u8 steps = 4) {
    return (u8)(v * (f32)steps) % 2 == (u8)(u * (f32)steps) % 2;
}

template <typename T>
struct RangeOf {
    T first, last;

    INLINE_XPU RangeOf() : RangeOf{0, 0} {}
    INLINE_XPU RangeOf(T first, T last) : first{first}, last{last} {}
    INLINE_XPU RangeOf(const RangeOf<T> &other) : RangeOf{other.first, other.last} {}

    INLINE_XPU bool contains(i32 v) const { return (first <= v) && (v <= last); }
    INLINE_XPU bool bounds(i32 v) const { return (first < v) && (v < last); }
    INLINE_XPU bool operator!() const { return last < first; }
    INLINE_XPU bool operator[](T v) const { return contains(v); }
    INLINE_XPU bool operator()(T v) const { return bounds(v); }
    INLINE_XPU void operator+=(T offset) {first += offset; last += offset;}
    INLINE_XPU void operator-=(T offset) {first -= offset; last -= offset;}
    INLINE_XPU void operator*=(T factor) {first *= factor; last *= factor;}
    INLINE_XPU void operator/=(T factor) {factor = 1 / factor; first *= factor; last *= factor;}
    INLINE_XPU void operator-=(const RangeOf<T> &rhs) { sub(rhs.first, rhs.last); }
    INLINE_XPU RangeOf<T> operator-(const RangeOf<T> &rhs) const {
        RangeOf<T> result{first, last};
        result.sub(rhs.first, rhs.last);
        return result;
    }
    INLINE_XPU void sub(T sub_first, T sub_last) {
        if (sub_last < sub_first) {
            T tmp = sub_last;
            sub_last = sub_first;
            sub_first = tmp;
        }
        if (last < sub_first || sub_last < first) {
            first = -1;
            last = -2;
        } else {
            first = first < sub_first ? sub_first : first;
            last = sub_last < last ? sub_last : last;
        }
    }
};
typedef RangeOf<f32> Range;
typedef RangeOf<i32> RangeI;

template <typename T>
struct RectOf {
    union {
        struct {
            T left;
            T right;
            T top;
            T bottom;
        };
        struct {
            RangeOf<T> x_range, y_range;
        };
    };

    INLINE_XPU RectOf(const RectOf<T> &other) : RectOf{other.x_range, other.y_range} {}
    INLINE_XPU RectOf(const RangeOf<T> &x_range, const RangeOf<T> &y_range) : x_range{x_range}, y_range{y_range} {}
    INLINE_XPU RectOf(T left = 0, T right = 0, T top = 0, T bottom = 0) : left{left}, right{right}, top{top}, bottom{bottom} {
        if (right < left) swap(&right, &left);
        if (bottom < top) swap(&top, &bottom);
    }

    INLINE_XPU bool contains(T x, T y) const { return x_range.contains(x) && y_range.contains(y); }
    INLINE_XPU bool bounds(T x, T y) const { return x_range.bounds(x) && y_range.bounds(y); }
    INLINE_XPU bool operator!() const { return !x_range || !y_range; }
    INLINE_XPU bool isOutsideOf(const RectOf<T> &other) {
        return (
                other.right < left || right < other.left ||
                other.bottom < top || bottom < other.top
        );
    }
    INLINE_XPU void operator+=(T offset) {x_range += offset; y_range += offset;}
    INLINE_XPU void operator-=(T offset) {x_range -= offset; y_range -= offset;}
    INLINE_XPU void operator*=(T factor) {x_range *= factor; y_range *= factor;}
    INLINE_XPU void operator/=(T factor) {x_range /= factor; y_range /= factor;}
    INLINE_XPU void operator-=(const RectOf<T> &rhs) { sub(rhs.x_range, rhs.y_range); }
    INLINE_XPU RectOf<T> operator-(const RectOf<T> &rhs) const {
        RectOf<T> result{x_range, y_range};
        result.sub(rhs.x_range, rhs.y_range);
        return result;
    }
    INLINE_XPU void sub(const RangeOf<T> &other_x_range, const RangeOf<T> &other_y_range) {
        x_range -= other_x_range;
        y_range -= other_y_range;
    }
};
typedef RectOf<f32> Rect;
typedef RectOf<i32> RectI;


enum CurveType {
    CurveType_None = 0,

    CurveType_Helix,
    CurveType_Coil,
    CurveType_Sphere,

    CurveType_Count
};
struct Curve {
    CurveType type{CurveType_None};
    f32 revolution_count{1}, thickness{0.1f};
};

enum GeometryType {
    GeometryType_None = 0,

    GeometryType_Mesh,
    GeometryType_Grid,
    GeometryType_Box,
    GeometryType_Curve,
    GeometryType_Tet,
    GeometryType_Quad,
    GeometryType_Sphere,
    GeometryType_Light,

    GeometryType_Count
};

enum BoxSide {
    BoxSide_None   = 0,
    BoxSide_Left   = 1,
    BoxSide_Bottom = 2,
    BoxSide_Back   = 4,
    BoxSide_Right  = 8,
    BoxSide_Top    = 16,
    BoxSide_Front  = 32
};


INLINE_XPU void setUVByBoxSide(BoxSide side, f32 X, f32 Y, f32 Z, f32 *u, f32 *v) {
    switch (side) {
        case BoxSide_Top: {
            *u = X;
            *v = Z;
        } break;
        case BoxSide_Bottom: {
            *u = -X;
            *v = -Z;
        } break;
        case BoxSide_Left: {
            *u = -Z;
            *v = Y;
        } break;
        case BoxSide_Right: {
            *u = Z;
            *v = Y;
        } break;
        case BoxSide_Front: {
            *u = X;
            *v = Y;
        } break;
        default: {
            *u = -X;
            *v = Y;
        } break;
    }
    *u = fast_mul_add(*u, 0.5f, 0.5f);
    *v = fast_mul_add(*v, 0.5f, 0.5f);
}

INLINE_XPU void setUVBySphere(f32 X, f32 Y, f32 Z, f32 *u, f32 *v, BoxSide *side = nullptr) {
    f32 z_over_x = X ? (Z / X) : 2;
    f32 y_over_x = X ? (Y / X) : 2;
    if (z_over_x <=  1 &&
        z_over_x >= -1 &&
        y_over_x <=  1 &&
        y_over_x >= -1) { // Right or Left
        *u = z_over_x;
        *v = X > 0 ? y_over_x : -y_over_x;
        if (side) *side = X > 0 ? BoxSide_Right : BoxSide_Left;
    } else {
        f32 x_over_z = Z ? (X / Z) : 2;
        f32 y_over_z = Z ? (Y / Z) : 2;
        if (x_over_z <=  1 &&
            x_over_z >= -1 &&
            y_over_z <=  1 &&
            y_over_z >= -1) { // Front or Back:
            *u = -x_over_z;
            *v = Z > 0 ? y_over_z : -y_over_z;
            if (side) *side = Z > 0 ? BoxSide_Front : BoxSide_Back;
        } else { // Top or Bottom
            *u = X / (Y > 0 ? Y : -Y);
            *v = Z / Y;
            if (side) *side = Y > 0 ? BoxSide_Top : BoxSide_Bottom;
        }
    }
    *u = fast_mul_add(*u, 0.5f, 0.5f);
    *v = fast_mul_add(*v, 0.5f, 0.5f);
}

struct Sides {
    union {
        u8 mask;
        struct {
            unsigned int left:1;
            unsigned int bottom:1;
            unsigned int back:1;
            unsigned int right:1;
            unsigned int top:1;
            unsigned int front:1;
        };
    };

    INLINE_XPU Sides() : mask{0} {}
    INLINE_XPU Sides(u8 mask) : mask{mask} {}
    INLINE_XPU Sides(f32 x, f32 y, f32 z) :
        left{signbit(x)},
        bottom{signbit(y)},
        back{signbit(z)},
        right{!signbit(x)},
        top{!signbit(y)},
        front{!signbit(z)}
    {}

    INLINE_XPU void flip() { mask = ~mask; }
    INLINE_XPU Sides flipped() const {
        Sides sides = *this;
        sides.flip();
        return sides;
    }
};

enum RenderMode {
    RenderMode_Normals,
    RenderMode_NormalMap,
    RenderMode_Beauty,
    RenderMode_Depth,
    RenderMode_MipLevel,
    RenderMode_UVs,
    RenderMode_Positions,
    RenderMode_CameraPos,
    RenderMode_Albedo
};

enum Axis {
    Axis_X = 1,
    Axis_Y = 2,
    Axis_Z = 4
};

struct OctantShifts {
    unsigned int x:2;
    unsigned int y:2;
    unsigned int z:2;

    INLINE_XPU OctantShifts() : x{0}, y{0}, z{0} {}

    INLINE_XPU OctantShifts(Sides sides) :
            x{(unsigned int)(3 * sides.left)},
            y{(unsigned int)(3 * sides.bottom)},
            z{(unsigned int)(3 * sides.back)}
    {}

    INLINE_XPU BoxSide getBoxSide(Axis axis) const {
        return (BoxSide)(
            (axis == Axis_X) * (Axis_X << x) |
            (axis == Axis_Y) * (Axis_Y << y) |
            (axis == Axis_Z) * (Axis_Z << z)
        );
    }
};

template <class T>
struct Orientation : T {
    INLINE_XPU Orientation(f32 x_radians = 0.0f, f32 y_radians = 0.0f, f32 z_radians = 0.0f) {
        setRotation(x_radians, y_radians, z_radians);
    }

    INLINE_XPU void rotate(f32 x_radians, f32 y_radians, f32 z_radians) {
        setRotation(x + x_radians, y + y_radians, x + z_radians);
    }

    INLINE_XPU void rotate(f32 x_radians, f32 y_radians) {
        setRotation(x + x_radians, y + y_radians);
    }

    INLINE_XPU void setRotation(f32 x_radians, f32 y_radians, f32 z_radians) {
        x = x_radians;
        y = y_radians;
        z = z_radians;
        _update();
    }

    INLINE_XPU void setRotation(f32 x_radians, f32 y_radians) {
        x = x_radians;
        y = y_radians;
        _update();
    }

    INLINE_XPU void rotateAroundX(f32 radians) {
        setRotationAroundX(x + radians);
    }

    INLINE_XPU void rotateAroundY(f32 radians) {
        setRotationAroundY(y + radians);
    }

    INLINE_XPU void rotateAroundZ(f32 radians) {
        setRotationAroundZ(z + radians);
    }

    INLINE_XPU void setRotationAroundX(f32 radians) {
        x = radians;
        _update();
    }

    INLINE_XPU void setRotationAroundY(f32 radians) {
        y = radians;
        _update();
    }

    INLINE_XPU void setRotationAroundZ(f32 radians) {
        z = radians;
        _update();
    }

    INLINE_XPU void reset() {
        this->setToIdentity();
        x = y = z = 0.0f;
    }

protected:
    f32 x = 0.0f, y = 0.0f, z = 0.0f;

    INLINE_XPU void _update() {
        if (z != 0.0f) this->setToRotationAroundZ(z); else this->setToIdentity();
        if (x != 0.0f) *this *= T::RotationAroundX(x);
        if (y != 0.0f) *this *= T::RotationAroundY(y);
    }
};

enum BRDFType {
    BRDF_Lambert,
    BRDF_Blinn,
    BRDF_Phong,
    BRDF_CookTorrance
};

enum ColorID {
    Black,
    White,
    Grey,

    Red,
    Green,
    Blue,

    Cyan,
    Magenta,
    Yellow,

    DarkRed,
    DarkGreen,
    DarkBlue,
    DarkGrey,

    BrightRed,
    BrightGreen,
    BrightBlue,
    BrightGrey,

    BrightCyan,
    BrightMagenta,
    BrightYellow,

    DarkCyan,
    DarkMagenta,
    DarkYellow,

    F0_Default,
    F0_Water,
    F0_Glass_Low,
    F0_Glass_High,
    F0_Plastic,
    F0_PlasticHight,
    F0_Ruby,

    F0_Diamond,
    F0_Iron,
    F0_Copper,
    F0_Gold,
    F0_Aluminium,
    F0_Silver
};

struct ByteColor {
    union {
        struct { u8 B, G, R, A; };
        u8 components[4];
        u32 value;
    };

    INLINE_XPU ByteColor(u8 R = 0, u8 G = 0, u8 B = 0, u8 A = 0) : B{B}, G{G}, R{R}, A{A} {}
    INLINE_XPU ByteColor(f32 r, f32 g, f32 b, f32 a = 0.0f) :
        B{(u8)(clampedValue(b) * FLOAT_TO_COLOR_COMPONENT)},
        G{(u8)(clampedValue(g) * FLOAT_TO_COLOR_COMPONENT)},
        R{(u8)(clampedValue(r) * FLOAT_TO_COLOR_COMPONENT)},
        A{(u8)(clampedValue(a) * FLOAT_TO_COLOR_COMPONENT)} {}

    INLINE_XPU ByteColor(u32 value) :
        B{(u8)value},
        G{(u8)(value >> 8)},
        R{(u8)(value >> 16)},
        A{(u8)(value >> 24)} {}
};

// Filmic Tone-Mapping: https://www.slideshare.net/naughty_dog/lighting-shading-by-john-hable
// ====================
// A = Shoulder Strength (i.e: 0.22)
// B = Linear Strength   (i.e: 0.3)
// C = Linear Angle      (i.e: 0.1)
// D = Toe Strength      (i.e: 0.2)
// E = Toe Numerator     (i.e: 0.01)
// F = Toe Denumerator   (i.e: 0.3)
// LinearWhite = Linear White Point Value (i.e: 11.2)
//   Note: E/F = Toe Angle
//   Note: i.e numbers are NOT gamma corrected(!)
//
// f(x) = ((x*(A*x+C*B)+D*E)/(x*(A*x+B)+D*F))-E/F
//
// FinalColor = f(LinearColor)/f(LinearWhite)
//
// i.e:
// x = max(0, LinearColor-0.004)
// GammaColor = (x*(6.2*x + 0.5))/(x*(6.2*x+1.7) + 0.06)
//
// A = 6.2
// B = 1.7
//
// C*B = 1/2
// D*F = 0.06
// D*E = 0
//
// C = 1/2*1/B = 1/2*1/1.7 = 1/(2*1.7) = 1/3.4 =
// D = 1
// F = 0.06
// E = 0

#define TONE_MAP__SHOULDER_STRENGTH 6.2f
#define TONE_MAP__TOE_STRENGTH 1
#define TONE_MAP__TOE_NUMERATOR 0
#define TONE_MAP__TOE_DENOMINATOR 1
#define TONE_MAP__TOE_ANGLE (TONE_MAP__TOE_NUMERATOR / TONE_MAP__TOE_DENOMINATOR)
#define TONE_MAP__LINEAR_ANGLE (1.0f/3.4f)
#define TONE_MAP__LINEAR_WHITE 1
#define TONE_MAP__LINEAR_STRENGTH 1
// LinearWhite = 1:
// f(LinearWhite) = f(1)
// f(LinearWhite) = (A + C*B + D*E)/(A + B + D*F) - E/F
#define TONE_MAPPED__LINEAR_WHITE ( \
    (                               \
        TONE_MAP__SHOULDER_STRENGTH + \
        TONE_MAP__LINEAR_ANGLE * TONE_MAP__LINEAR_STRENGTH + \
        TONE_MAP__TOE_STRENGTH * TONE_MAP__TOE_NUMERATOR \
    ) / (                           \
        TONE_MAP__SHOULDER_STRENGTH + TONE_MAP__LINEAR_STRENGTH + \
        TONE_MAP__TOE_STRENGTH * TONE_MAP__TOE_DENOMINATOR  \
    ) - TONE_MAP__TOE_ANGLE \
)

INLINE_XPU f32 toneMapped(f32 LinearColor) {
    f32 x = LinearColor - 0.004f;
    if (x < 0.0f) x = 0.0f;
    f32 x2 = x*x;
    f32 x2_times_sholder_strength = x2 * TONE_MAP__SHOULDER_STRENGTH;
    f32 x_times_linear_strength   =  x * TONE_MAP__LINEAR_STRENGTH;
    return (
                   (
                           (
                                   x2_times_sholder_strength + x*x_times_linear_strength + TONE_MAP__TOE_STRENGTH*TONE_MAP__TOE_NUMERATOR
                           ) / (
                                   x2_times_sholder_strength +   x_times_linear_strength + TONE_MAP__TOE_STRENGTH*TONE_MAP__TOE_DENOMINATOR
                           )
                   ) - TONE_MAP__TOE_ANGLE
           ) / (TONE_MAPPED__LINEAR_WHITE);
}


INLINE_XPU f32 gammaCorrected(f32 x) {
    return (x <= 0.0031308f ? (x * 12.92f) : (1.055f * powf(x, 1.0f/2.4f) - 0.055f));
}

INLINE_XPU f32 gammaCorrectedApproximately(f32 x) {
    return powf(x, 1.0f/2.2f);
}
INLINE_XPU f32 toneMappedBaked(f32 LinearColor) {
    // x = max(0, LinearColor-0.004)
    // GammaColor = (x*(6.2*x + 0.5))/(x*(6.2*x+1.7) + 0.06)
    // GammaColor = (x*x*6.2 + x*0.5)/(x*x*6.2 + x*1.7 + 0.06)

    f32 x = LinearColor - 0.004f;
    if (x < 0.0f) x = 0.0f;
    f32 x2_times_sholder_strength = x * x * 6.2f;
    return (x2_times_sholder_strength + x*0.5f)/(x2_times_sholder_strength + x*1.7f + 0.06f);
}

struct Color {
    union {
        struct { f32 red, green, blue; };
        struct { f32 r  , g    , b   ; };
        f32 components[3];
    };

    INLINE_XPU Color() : r{0.0f}, g{0.0f}, b{0.0f} {}
    INLINE_XPU Color(u8 R, u8 G, u8 B) : red{(f32)R * COLOR_COMPONENT_TO_FLOAT}, green{(f32)G * COLOR_COMPONENT_TO_FLOAT}, blue{(f32)B * COLOR_COMPONENT_TO_FLOAT} {}
    INLINE_XPU Color(ByteColor byte_color) : Color{byte_color.R, byte_color.G, byte_color.B} {}
    INLINE_XPU Color(u32 value) : Color{ByteColor{value}} {}
    INLINE_XPU Color(f32 value) : red{value}, green{value}, blue{value} {}
    INLINE_XPU Color(f32 red, f32 green, f32 blue) : red{red}, green{green}, blue{blue} {}
    INLINE_XPU Color(enum ColorID color_id) : Color{0.0f} {
        switch (color_id) {
            case Black: break;
            case White: *this = 1.0f; break;
            case Grey: *this = 0.5f; break;
            case DarkGrey: *this = 0.25f; break;
            case BrightGrey: *this = 0.75f; break;

            case Red: red = 1.0f; break;
            case Green: green = 1.0f; break;
            case Blue: blue = 1.0f; break;

            case DarkRed: red = 0.5f; break;
            case DarkGreen: green = 0.5f; break;
            case DarkBlue: blue = 0.5f; break;

            case DarkCyan: green = 0.5f; blue = 0.5f; break;
            case DarkMagenta: red = 0.5f; blue = 0.5f; break;
            case DarkYellow: red = 0.5f; green = 0.5f; break;

            case BrightRed: red = 1.0f; green = 0.5f; blue = 0.5f; break;
            case BrightGreen: red = 0.5f; green = 1.0f; blue = 0.5f; break;
            case BrightBlue: red = 0.5f; green = 0.5f; blue = 1.0f; break;

            case Cyan: blue = 1.0f; green = 1.0f; break;
            case Magenta: red = 1.0f; blue = 1.0f; break;
            case Yellow: red = 1.0f; green = 1.0f; break;

            case BrightCyan: green = 0.75f; blue = 0.75f; break;
            case BrightMagenta: red = 0.75f; blue = 0.75f; break;
            case BrightYellow: red = 0.75f; green = 0.75f; break;

            // Dialectrics (Fresnel):
            case F0_Default: *this = 0.04f; break;
            case F0_Water: *this = 0.02f; break;
            case F0_Plastic: *this = 0.03f; break;
            case F0_PlasticHight: *this = 0.05f; break;
            case F0_Glass_Low: *this = 0.03f; break;
            case F0_Glass_High: *this = 0.08f; break;
            case F0_Ruby: *this = 0.08f; break;
            case F0_Diamond: *this = 0.17f; break;

            // Conductors (Fresnel):
            case F0_Iron: red = 0.56f; green = 0.57f; blue = 0.58f; break;
            case F0_Copper: red = 0.95f; green = 0.64f; blue = 0.54f; break;
            case F0_Gold: red = 1.0f; green = 0.71f; blue = 0.29f; break;
            case F0_Aluminium: red = 0.91f; green = 0.92f; blue = 0.92f; break;
            case F0_Silver: red = 0.95f; green = 0.93f; blue = 0.88f; break;
        }
    }

    INLINE_XPU Color& operator = (f32 value) {
        r = g = b = value;
        return *this;
    }

    INLINE_XPU void applyToneMapping() {
        r = toneMappedBaked(r);
        g = toneMappedBaked(g);
        b = toneMappedBaked(b);
    }

    INLINE_XPU Color exp(f32 exponent) const {
        return {
            expf(r * exponent),
            expf(g * exponent),
            expf(b * exponent)
        };
    }

    INLINE_XPU void applyGamma(f32 gamma = 2.2f) {
        r = powf(r, gamma);
        g = powf(g, gamma);
        b = powf(b, gamma);
    }

    INLINE_XPU Color gammaCorrected(f32 gamma = 2.2f) const {
        Color color{*this};
        color.applyGamma(gamma);
        return color;
    }

    INLINE_XPU ByteColor toByteColor(f32 opacity = 1.0f) const {
        return ByteColor{r, g, b, opacity};
    }

    INLINE_XPU Color clamped() const {
        return {
                clampedValue(r),
                clampedValue(g),
                clampedValue(b)
        };
    }

    INLINE_XPU  void setByHex(i32 hex) {
        r = (float)((0xFF0000 & hex) >> 16) * COLOR_COMPONENT_TO_FLOAT;
        g = (float)((0x00FF00 & hex) >>  8) * COLOR_COMPONENT_TO_FLOAT;
        b = (float)( 0x0000FF & hex)        * COLOR_COMPONENT_TO_FLOAT;
    }

    INLINE_XPU Color& operator = (ColorID color_id) {
        *this  = Color(color_id);
        return *this;
    }

    INLINE_XPU Color& operator = (ByteColor byte_color) {
        *this  = Color(byte_color);
        return *this;
    }

    INLINE_XPU Color& operator = (u32 value) {
        *this  = Color(value);
        return *this;
    }

    INLINE_XPU Color operator + (const Color &rhs) const {
        return {
                r + rhs.r,
                g + rhs.g,
                b + rhs.b
        };
    }

    INLINE_XPU Color operator + (f32 scalar) const {
        return {
                r + scalar,
                g + scalar,
                b + scalar
        };
    }

    INLINE_XPU Color& operator += (const Color &rhs) {
        r += rhs.r;
        g += rhs.g;
        b += rhs.b;
        return *this;
    }

    INLINE_XPU Color& operator += (f32 scalar) {
        r += scalar;
        g += scalar;
        b += scalar;
        return *this;
    }

    INLINE_XPU Color operator - (const Color &rhs) const {
        return {
                r - rhs.r,
                g - rhs.g,
                b - rhs.b
        };
    }

    INLINE_XPU Color operator - (f32 scalar) const {
        return {
                r - scalar,
                g - scalar,
                b - scalar
        };
    }

    INLINE_XPU Color& operator -= (const Color &rhs) {
        r -= rhs.r;
        g -= rhs.g;
        b -= rhs.b;
        return *this;
    }

    INLINE_XPU Color& operator -= (f32 scalar) {
        r -= scalar;
        g -= scalar;
        b -= scalar;
        return *this;
    }

    INLINE_XPU Color operator * (const Color &rhs) const {
        return {
                r * rhs.r,
                g * rhs.g,
                b * rhs.b
        };
    }

    INLINE_XPU Color operator * (f32 scalar) const {
        return {
                r * scalar,
                g * scalar,
                b * scalar
        };
    }

    INLINE_XPU Color& operator *= (const Color &rhs) {
        r *= rhs.r;
        g *= rhs.g;
        b *= rhs.b;
        return *this;
    }

    INLINE_XPU Color& operator *= (f32 scalar) {
        r *= scalar;
        g *= scalar;
        b *= scalar;
        return *this;
    }

    INLINE_XPU Color operator / (const Color &rhs) const {
        return {
                r / rhs.r,
                g / rhs.g,
                b / rhs.b
        };
    }

    INLINE_XPU Color operator / (f32 scalar) const {
        scalar = 1.0f / scalar;
        return {
                r * scalar,
                g * scalar,
                b * scalar
        };
    }

    INLINE_XPU Color& operator /= (const Color &rhs) {
        r /= rhs.r;
        g /= rhs.g;
        b /= rhs.b;
        return *this;
    }

    INLINE_XPU Color& operator /= (f32 scalar) {
        scalar = 1.0f / scalar;
        r *= scalar;
        g *= scalar;
        b *= scalar;
        return *this;
    }

    INLINE_XPU Color lerpTo(const Color &to, f32 by) const {
        return (to - *this).scaleAdd(by, *this);
    }

    INLINE_XPU Color scaleAdd(f32 factor, const Color &to_be_added) const {
        return {
                fast_mul_add(r, factor, to_be_added.r),
                fast_mul_add(g, factor, to_be_added.g),
                fast_mul_add(b, factor, to_be_added.b)
        };
    }

    INLINE_XPU Color scaleAdd(f32 factor, f32 to_be_added) const {
        return {
                fast_mul_add(r, factor, to_be_added),
                fast_mul_add(g, factor, to_be_added),
                fast_mul_add(b, factor, to_be_added)
        };
    }

    INLINE_XPU Color mulAdd(const Color &factors, const Color &to_be_added) const {
        return {
                fast_mul_add(r, factors.r, to_be_added.r),
                fast_mul_add(g, factors.g, to_be_added.g),
                fast_mul_add(b, factors.b, to_be_added.b)
        };
    }
};

INLINE_XPU Color operator - (f32 lhs, const Color &rhs) {
    return {
            lhs - rhs.r,
            lhs - rhs.g,
            lhs - rhs.b
    };
}

INLINE_XPU Color operator + (f32 lhs, const Color &rhs) {
    return {
            lhs + rhs.r,
            lhs + rhs.g,
            lhs + rhs.b
    };
}

INLINE_XPU Color operator / (f32 lhs, const Color &rhs) {
    return {
            lhs / rhs.r,
            lhs / rhs.g,
            lhs / rhs.b
    };
}

INLINE_XPU Color operator * (f32 lhs, const Color &rhs) {
    return {
            lhs * rhs.r,
            lhs * rhs.g,
            lhs * rhs.b
    };
}

struct Pixel {
    Color color;
    f32 opacity;

    INLINE_XPU Pixel(Color color, f32 opacity = 1.0f) : color{color}, opacity{opacity} {}
    INLINE_XPU Pixel(f32 red = 0.0f, f32 green = 0.0f, f32 blue = 0.0f, f32 opacity = 0.0f) : color{red, green, blue}, opacity{opacity} {}
    INLINE_XPU Pixel(enum ColorID color_id, f32 opacity = 1.0f) : Pixel{Color(color_id), opacity} {}

    INLINE_XPU Pixel(ByteColor byte_color) : color{Color{byte_color}}, opacity{((f32)byte_color.A) * COLOR_COMPONENT_TO_FLOAT} {}
    INLINE_XPU Pixel(u32 value) : Pixel{ByteColor{value}} {}
    INLINE_XPU Pixel(u8 R, u8 G, u8 B, u8 A) : Pixel{ByteColor{R, G, B, A}} {}
    INLINE_XPU Pixel(f32 value, f32 opacity = 1.0f) : color{Color{value, value, value}}, opacity{opacity} {}

    INLINE_XPU Pixel lerpTo(const Pixel &to, f32 by) {
        return {
            color.lerpTo(to.color, by),
            opacity + (to.opacity - opacity) * by
        };
    }

    INLINE_XPU Pixel& operator = (f32 value) {
        color = value;
        opacity = 0.0f;
        return *this;
    }

    INLINE_XPU Pixel& operator = (ColorID color_id) {
        color = color_id;
        opacity = 0.0f;
        return *this;
    }

    INLINE_XPU Pixel& operator = (ByteColor byte_color) {
        color = byte_color;
        opacity = ((f32)byte_color.A) * COLOR_COMPONENT_TO_FLOAT;
        return *this;
    }

    INLINE_XPU Pixel& operator = (u32 value) {
        ByteColor byte_color{value};
        color = byte_color;
        opacity = ((f32)byte_color.A) * COLOR_COMPONENT_TO_FLOAT;;
        return *this;
    }

    INLINE_XPU Pixel operator * (f32 factor) const {
        return {
            color * factor,
            opacity * factor
        };
    }

    INLINE_XPU Pixel operator + (const Pixel &rhs) const {
        return {
            color + rhs.color,
            opacity + rhs.opacity
        };
    }

    INLINE_XPU Pixel& operator += (const Pixel &rhs) {
        color += rhs.color;
        opacity += rhs.opacity;
        return *this;
    }

    INLINE_XPU Pixel& operator *= (const Pixel &rhs) {
        color *= rhs.color;
        opacity *= rhs.opacity;
        return *this;
    }

    INLINE_XPU Pixel alphaBlendOver(const Pixel &background) const {
        return *this + background * (1.0f - opacity);
    }

    INLINE_XPU u32 asContent() const {
        u8 R = (u8)(color.r > 1.0f ? MAX_COLOR_VALUE : (FLOAT_TO_COLOR_COMPONENT * sqrt(color.r)));
        u8 G = (u8)(color.g > 1.0f ? MAX_COLOR_VALUE : (FLOAT_TO_COLOR_COMPONENT * sqrt(color.g)));
        u8 B = (u8)(color.b > 1.0f ? MAX_COLOR_VALUE : (FLOAT_TO_COLOR_COMPONENT * sqrt(color.b)));
        return R << 16 | G << 8 | B;
    }
};

struct TiledGridDimensions {
    u32 width = 0;
    u32 height = 0;
    u32 size = 0;
    u32 stride = 0;

    u32 tile_width = 0;
    u32 tile_height = 0;

    XPU void updateDimensions(u32 Width, u32 Height, u32 Stride = 0) {
        stride = Stride == 0 ? Width : Stride;
        width = Width;
        height = Height;
        size = stride * height;
    }

    XPU void updateTileDimensions(u32 TileWidth, u32 TileHeight) {
        tile_width = TileWidth;
        tile_height = TileHeight;
    }
};

struct TiledGridInfo {
    u32 tile_width = 0;
    u32 tile_height = 0;
    u32 tile_size = 0;
    u32 rows = 0;
    u32 columns = 0;
    u32 right_halo = 0;
    u32 bottom_halo = 0;
    u32 right_column = 0;
    u32 bottom_row = 0;
    u32 right_column_tile_stride = 0;
    u32 right_column_tile_size = 0;
    u32 bottom_row_tile_height = 0;
    u32 bottom_row_tile_size = 0;
    u32 row_size = 0;

    u32 tile_x = 0;
    u32 tile_y = 0;
    u32 column = 0;
    u32 row = 0;
    u32 x = 0;
    u32 y = 0;

    INLINE_XPU TiledGridInfo(const TiledGridDimensions &dim) :
            tile_width{dim.tile_width},
            tile_height{dim.tile_height},
            tile_size{dim.tile_width * dim.tile_height},
            rows{   ((dim.height - 1) / dim.tile_height) + 1},
            columns{((dim.width  - 1) / dim.tile_width ) + 1},
            right_column{ dim.stride % dim.tile_width},
            right_halo{ dim.stride % dim.tile_width},
            bottom_halo{dim.height % dim.tile_height}
    {
        right_column = columns - 1;
        bottom_row = rows - 1;
        right_column_tile_stride = right_halo == 0 ? tile_width : right_halo;
        right_column_tile_size = right_column_tile_stride * tile_height;
        bottom_row_tile_height = bottom_halo == 0 ? tile_height : bottom_halo;
        bottom_row_tile_size = tile_width * bottom_row_tile_height;
        row_size = right_column * tile_size + right_column_tile_size;
    }

    INLINE_XPU void setCoords(u32 X, u32 Y) {
        x = X;
        y = Y;
        tile_x = x % tile_width;
        tile_y = y % tile_height;
        column = x / tile_width;
        row    = y / tile_height;
    }

    INLINE_XPU void updateGlobalCoords() {
        x = tile_x + column * tile_width;
        y = tile_y + row * tile_height;
    }

    INLINE_XPU u32 getOffset() const {
        u32 row_tile_stride = column == right_column ? right_column_tile_stride : tile_width;
        u32 row_tile_size = row == bottom_row ? bottom_row_tile_size : tile_size;
        return row * row_size + column * row_tile_size + row_tile_stride * tile_y + tile_x;
    }

    INLINE_XPU u32 getOffset(u32 X, u32 Y) {
        setCoords(X, Y);
        return getOffset();
    }
};

union ImageFlags {
    struct {
        unsigned int alpha:1;
        unsigned int linear:1;
        unsigned int tile:1;
        unsigned int channel:1;
        unsigned int mipmap:1;
        unsigned int flip:1;
        unsigned int wrap:1;
        unsigned int normal:1;
        unsigned int cubemap:1;
    };
    u32 flags = 0;
};

struct ImageInfo : TiledGridDimensions {
    u32 mip_count = 0;
    ImageFlags flags;
};


template <typename T>
struct Image : ImageInfo {
    T* content = nullptr;
    INLINE_XPU T* operator[] (int row) const { return content + row*(flags.channel ? (width * (flags.alpha ? 4 : 3)) : width); }
};

struct PixelImage : Image<Pixel> {};
struct FloatImage : Image<f32> {};
struct ByteColorImage : Image<ByteColor> {};

#define PIXEL_SIZE (sizeof(Pixel))
#define CANVAS_PIXELS_SIZE (MAX_WINDOW_SIZE * PIXEL_SIZE * 4)
#define CANVAS_DEPTHS_SIZE (MAX_WINDOW_SIZE * sizeof(f32) * 4)
#define CANVAS_SIZE (CANVAS_PIXELS_SIZE + CANVAS_DEPTHS_SIZE)

struct Dimensions {
    u32 width_times_height;
    f32 width_over_height;
    f32 height_over_width;
    f32 f_width;
    f32 f_height;
    f32 h_width;
    f32 h_height;
    u16 width;
    u16 height;
    u16 stride;

    void update(u16 Width, u16 Height) {
        width = Width;
        height = Height;
        stride = Width;
        width_times_height = width * height;
        f_width  = (f32)width;
        f_height = (f32)height;
        h_width  = f_width  * 0.5f;
        h_height = f_height * 0.5f;
        width_over_height  = f_width  / f_height;
        height_over_width  = f_height / f_width;
    }
};


enum AntiAliasing {
    NoAA,
    MSAA,
    SSAA
};


struct CanvasData {
    Dimensions dimensions;
    AntiAliasing antialias;
    Pixel *pixels;
    f32 *depths;
    u32 *content;

    CanvasData() = default;

    XPU void setPixel(i32 x, i32 y, const Color &color, f32 depth) const {
        int w = dimensions.width;
        int h = dimensions.height;
        if (antialias == SSAA) {
            w <<= 1;
            h <<= 1;
        }
        if (x < 0 || y < 0 || x >= w || y >= h)
            return;

        Pixel pixel{color.clamped(), 1};
        pixel.color *= pixel.color;

        u32 offset = antialias == SSAA ? ((dimensions.stride * (y >> 1) + (x >> 1)) * 4 + (2 * (y & 1)) + (x & 1)) : (dimensions.stride * y + x);
        Pixel *out_pixel = pixels + offset;
        f32 *out_depth = depths + (antialias == MSAA ? offset * 4 : offset);
        *out_pixel = pixel;
        out_depth[0] = depth;
        if (antialias == MSAA) out_depth[1] = out_depth[2] = out_depth[3] = 0;
    }
};


struct RayTracerSettings {
    u8 max_depth;
    char skybox_color_texture_id;
    char skybox_radiance_texture_id;
    char skybox_irradiance_texture_id;
    RenderMode render_mode;
    ColorID mip_level_colors[9];
    bool useOptiX;
};

struct SceneCountsData {
    u32 geometries, cameras, lights, materials, textures, meshes, grids, boxes, tets, quads, curves;
};