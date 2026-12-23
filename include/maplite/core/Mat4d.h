#pragma once

#include <QMatrix4x4>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

namespace maplite {

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    Vec3d operator+(const Vec3d& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3d operator-(const Vec3d& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3d operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3d operator/(double s) const { return {x / s, y / s, z / s}; }
    double dot(const Vec3d& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3d cross(const Vec3d& o) const
    {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    double length() const { return std::sqrt(x * x + y * y + z * z); }
    double lengthSquared() const { return x * x + y * y + z * z; }
};

inline Vec3d operator*(double s, const Vec3d& v) { return v * s; }

/** Column-major double precision 4x4 matrix (matches glTF / 3D Tiles layout). */
struct Mat4d {
    double m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    static Mat4d identity() { return Mat4d{}; }

    static Mat4d translate(double x, double y, double z)
    {
        Mat4d r;
        r.m[12] = x;
        r.m[13] = y;
        r.m[14] = z;
        return r;
    }

    static Mat4d scale(double x, double y, double z)
    {
        Mat4d r;
        r.m[0] = x;
        r.m[5] = y;
        r.m[10] = z;
        return r;
    }

    static Mat4d fromColumnMajor(const double* data)
    {
        Mat4d r;
        if (data) {
            std::memcpy(r.m, data, sizeof(r.m));
        }
        return r;
    }

    /** Build from a 3x3 rotation/scale matrix (row-major r[row*3+col]) and translation. */
    static Mat4d fromRotationTranslation(const double r[9], double tx, double ty, double tz)
    {
        Mat4d out;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                out.m[col * 4 + row] = r[row * 3 + col];
            }
        }
        out.m[12] = tx;
        out.m[13] = ty;
        out.m[14] = tz;
        return out;
    }

    Mat4d operator*(const Mat4d& o) const
    {
        Mat4d r;
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                double sum = 0.0;
                for (int k = 0; k < 4; ++k) {
                    sum += m[k * 4 + row] * o.m[col * 4 + k];
                }
                r.m[col * 4 + row] = sum;
            }
        }
        return r;
    }

    Vec3d transformPoint(const Vec3d& p) const
    {
        return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
                m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
                m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
    }

    Vec3d transformVector(const Vec3d& v) const
    {
        return {m[0] * v.x + m[4] * v.y + m[8] * v.z,
                m[1] * v.x + m[5] * v.y + m[9] * v.z,
                m[2] * v.x + m[6] * v.y + m[10] * v.z};
    }

    Mat4d inverse() const
    {
        // Gauss-Jordan with partial pivoting on a 4x4 double matrix.
        double a[4][8];
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                a[row][col] = m[col * 4 + row];
                a[row][4 + col] = (row == col) ? 1.0 : 0.0;
            }
        }
        for (int col = 0; col < 4; ++col) {
            int pivot = col;
            double best = std::abs(a[col][col]);
            for (int row = col + 1; row < 4; ++row) {
                const double v = std::abs(a[row][col]);
                if (v > best) {
                    best = v;
                    pivot = row;
                }
            }
            if (best < 1e-300) {
                return Mat4d::identity();
            }
            if (pivot != col) {
                for (int k = 0; k < 8; ++k) {
                    std::swap(a[col][k], a[pivot][k]);
                }
            }
            const double invPivot = 1.0 / a[col][col];
            for (int k = 0; k < 8; ++k) {
                a[col][k] *= invPivot;
            }
            for (int row = 0; row < 4; ++row) {
                if (row == col) {
                    continue;
                }
                const double factor = a[row][col];
                if (factor == 0.0) {
                    continue;
                }
                for (int k = 0; k < 8; ++k) {
                    a[row][k] -= factor * a[col][k];
                }
            }
        }
        Mat4d r;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                r.m[col * 4 + row] = a[row][4 + col];
            }
        }
        return r;
    }

    /** 3x3 upper-left part as row-major array. */
    void rotation3x3(double out[9]) const
    {
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                out[row * 3 + col] = m[col * 4 + row];
            }
        }
    }

    Mat4d withZeroTranslation() const
    {
        Mat4d r = *this;
        r.m[12] = r.m[13] = r.m[14] = 0.0;
        return r;
    }

    QMatrix4x4 toFloat() const
    {
        QMatrix4x4 out;
        float* d = out.data();
        for (int i = 0; i < 16; ++i) {
            d[i] = static_cast<float>(m[i]);
        }
        return out;
    }

    /** Write the 3x3 part into a QMatrix4x4 (translation left untouched). */
    void rotationToFloat(QMatrix4x4& out) const
    {
        float* d = out.data();
        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 3; ++row) {
                d[col * 4 + row] = static_cast<float>(m[col * 4 + row]);
            }
        }
    }
};

} // namespace maplite
