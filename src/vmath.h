// Minimal vector / matrix math for the voxel engine. Column-major matrices (OpenGL).
#pragma once
#include <cmath>

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3() {}
    Vec3(float X, float Y, float Z) : x(X), y(Y), z(Z) {}
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    float len() const { return std::sqrt(x * x + y * y + z * z); }
    Vec3 norm() const { float l = len(); return l > 1e-8f ? Vec3{x / l, y / l, z / l} : Vec3{0, 0, 0}; }
};

inline float vdot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 vcross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Vec3 vlerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }

// Double-precision position for the player so far-from-origin worlds stay stable.
struct Vec3d {
    double x = 0, y = 0, z = 0;
    Vec3d() {}
    Vec3d(double X, double Y, double Z) : x(X), y(Y), z(Z) {}
    Vec3 toF() const { return {(float)x, (float)y, (float)z}; }
};

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float smoothstepf(float e0, float e1, float x) {
    float t = clampf((x - e0) / (e1 - e0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

struct Mat4 {
    float m[16] = {}; // column-major: m[col*4 + row]

    static Mat4 identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.f;
        return r;
    }
    static Mat4 perspective(float fovyRad, float aspect, float znear, float zfar) {
        Mat4 r;
        float f = 1.f / std::tan(fovyRad * 0.5f);
        r.m[0] = f / aspect;
        r.m[5] = f;
        r.m[10] = (zfar + znear) / (znear - zfar);
        r.m[11] = -1.f;
        r.m[14] = (2.f * zfar * znear) / (znear - zfar);
        return r;
    }
    // Rotation-only view matrix (camera at origin) from an orthonormal basis.
    static Mat4 viewRot(const Vec3& right, const Vec3& up, const Vec3& fwd) {
        Mat4 r = identity();
        r.m[0] = right.x; r.m[4] = right.y; r.m[8]  = right.z;
        r.m[1] = up.x;    r.m[5] = up.y;    r.m[9]  = up.z;
        r.m[2] = -fwd.x;  r.m[6] = -fwd.y;  r.m[10] = -fwd.z;
        return r;
    }
    Mat4 operator*(const Mat4& o) const {
        Mat4 r;
        for (int c = 0; c < 4; c++)
            for (int row = 0; row < 4; row++) {
                float s = 0;
                for (int k = 0; k < 4; k++) s += m[k * 4 + row] * o.m[c * 4 + k];
                r.m[c * 4 + row] = s;
            }
        return r;
    }
};

// Frustum planes extracted from a view-projection matrix (Gribb-Hartmann).
// Test boxes in the same space the VP transforms from (we use camera-relative world space).
struct Frustum {
    float pl[6][4];
    void fromVP(const Mat4& vp) {
        const float* m = vp.m;
        auto row = [&](int i, float* out) {
            out[0] = m[0 * 4 + i]; out[1] = m[1 * 4 + i]; out[2] = m[2 * 4 + i]; out[3] = m[3 * 4 + i];
        };
        float r0[4], r1[4], r2[4], r3[4];
        row(0, r0); row(1, r1); row(2, r2); row(3, r3);
        for (int i = 0; i < 4; i++) {
            pl[0][i] = r3[i] + r0[i]; // left
            pl[1][i] = r3[i] - r0[i]; // right
            pl[2][i] = r3[i] + r1[i]; // bottom
            pl[3][i] = r3[i] - r1[i]; // top
            pl[4][i] = r3[i] + r2[i]; // near
            pl[5][i] = r3[i] - r2[i]; // far
        }
        for (int p = 0; p < 6; p++) {
            float l = std::sqrt(pl[p][0] * pl[p][0] + pl[p][1] * pl[p][1] + pl[p][2] * pl[p][2]);
            if (l > 1e-8f) for (int i = 0; i < 4; i++) pl[p][i] /= l;
        }
    }
    bool boxVisible(const Vec3& mn, const Vec3& mx) const {
        for (int p = 0; p < 6; p++) {
            // positive vertex test
            float x = pl[p][0] >= 0 ? mx.x : mn.x;
            float y = pl[p][1] >= 0 ? mx.y : mn.y;
            float z = pl[p][2] >= 0 ? mx.z : mn.z;
            if (pl[p][0] * x + pl[p][1] * y + pl[p][2] * z + pl[p][3] < 0) return false;
        }
        return true;
    }
};
