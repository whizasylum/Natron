/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Geo3D.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>

NATRON_NAMESPACE_ENTER

namespace Geo3D {
namespace {
const double kPi = 3.14159265358979323846;

inline double
toRadians(double degrees)
{
    return degrees * kPi / 180.;
}
} // namespace

// ---------------------------------------------------------------------------------------------- matrices

Mat4::Mat4()
{
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            m[r][c] = (r == c) ? 1. : 0.;
        }
    }
}

Mat4
Mat4::translation(double x,
                  double y,
                  double z)
{
    Mat4 ret;

    ret.m[0][3] = x;
    ret.m[1][3] = y;
    ret.m[2][3] = z;

    return ret;
}

Mat4
Mat4::scaling(double x,
              double y,
              double z)
{
    Mat4 ret;

    ret.m[0][0] = x;
    ret.m[1][1] = y;
    ret.m[2][2] = z;

    return ret;
}

Mat4
Mat4::rotation(int axis,
               double degrees)
{
    Mat4 ret;
    const double c = std::cos( toRadians(degrees) );
    const double s = std::sin( toRadians(degrees) );
    const int a = (axis + 1) % 3;
    const int b = (axis + 2) % 3;

    ret.m[a][a] = c;
    ret.m[a][b] = -s;
    ret.m[b][a] = s;
    ret.m[b][b] = c;

    return ret;
}

Mat4
Mat4::operator*(const Mat4& o) const
{
    Mat4 ret;

    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            ret.m[r][c] = m[r][0] * o.m[0][c] + m[r][1] * o.m[1][c] + m[r][2] * o.m[2][c] + m[r][3] * o.m[3][c];
        }
    }

    return ret;
}

Vec3
Mat4::transformPoint(const Vec3& p) const
{
    const double x = m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3];
    const double y = m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3];
    const double z = m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + m[2][3];
    const double w = m[3][0] * p.x + m[3][1] * p.y + m[3][2] * p.z + m[3][3];

    if ( (w != 1.) && (w != 0.) ) {
        return Vec3(x / w, y / w, z / w);
    }

    return Vec3(x, y, z);
}

Vec3
Mat4::transformVector(const Vec3& v) const
{
    return Vec3(m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z,
                m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z,
                m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z);
}

bool
Mat4::inverse(Mat4* inv) const
{
    // Gauss-Jordan with partial pivoting
    double a[4][8];

    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            a[r][c] = m[r][c];
            a[r][c + 4] = (r == c) ? 1. : 0.;
        }
    }
    for (int col = 0; col < 4; ++col) {
        int pivot = col;
        for (int r = col + 1; r < 4; ++r) {
            if ( std::fabs(a[r][col]) > std::fabs(a[pivot][col]) ) {
                pivot = r;
            }
        }
        if (std::fabs(a[pivot][col]) < 1e-300) {
            *inv = Mat4();

            return false;
        }
        if (pivot != col) {
            for (int c = 0; c < 8; ++c) {
                std::swap(a[pivot][c], a[col][c]);
            }
        }
        const double d = 1. / a[col][col];
        for (int c = 0; c < 8; ++c) {
            a[col][c] *= d;
        }
        for (int r = 0; r < 4; ++r) {
            if (r != col) {
                const double f = a[r][col];
                if (f != 0.) {
                    for (int c = 0; c < 8; ++c) {
                        a[r][c] -= f * a[col][c];
                    }
                }
            }
        }
    }
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            inv->m[r][c] = a[r][c + 4];
        }
    }

    return true;
}

bool
Mat4::isIdentity() const
{
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            if ( m[r][c] != ( (r == c) ? 1. : 0. ) ) {
                return false;
            }
        }
    }

    return true;
}

TransformParams::TransformParams()
    : order(eTransformOrderSRT)
    , rotationOrder(eRotationOrderZXY)
    , uniformScale(1.)
{
    for (int i = 0; i < 3; ++i) {
        translate[i] = rotate[i] = skew[i] = pivot[i] = pivotRotate[i] = 0.;
        scale[i] = 1.;
    }
}

Mat4
makeTransform(const TransformParams& p)
{
    // The axes of the rotation order, first applied first
    static const int rotationAxes[6][3] = {
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
    };
    // The operations of the transform order, first applied first: 0 scale, 1 rotate, 2 translate
    static const int operations[6][3] = {
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
    };
    Mat4 rotation;

    for (int i = 0; i < 3; ++i) {
        const int axis = rotationAxes[p.rotationOrder][i];
        rotation = Mat4::rotation(axis, p.rotate[axis]) * rotation;
    }
    // The skew is done with the rotation, before it
    Mat4 skew;
    skew.m[0][1] = std::tan( toRadians(p.skew[0]) );
    skew.m[1][0] = std::tan( toRadians(p.skew[1]) );
    skew.m[1][2] = std::tan( toRadians(p.skew[2]) );
    rotation = rotation * skew;
    const Mat4 scale = Mat4::scaling(p.scale[0] * p.uniformScale, p.scale[1] * p.uniformScale, p.scale[2] * p.uniformScale);
    const Mat4 translate = Mat4::translation(p.translate[0], p.translate[1], p.translate[2]);
    // The axes of the pivot
    Mat4 pivotRotation;
    for (int axis = 0; axis < 3; ++axis) {
        pivotRotation = Mat4::rotation(axis, p.pivotRotate[axis]) * pivotRotation;
    }
    Mat4 pivotRotationInverse; // a rotation: its transpose
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            pivotRotationInverse.m[r][c] = pivotRotation.m[c][r];
        }
    }
    Mat4 ret = pivotRotationInverse * Mat4::translation(-p.pivot[0], -p.pivot[1], -p.pivot[2]);
    for (int i = 0; i < 3; ++i) {
        switch (operations[p.order][i]) {
        case 0:
            ret = scale * ret;
            break;
        case 1:
            ret = rotation * ret;
            break;
        default:
            ret = translate * ret;
            break;
        }
    }

    return Mat4::translation(p.pivot[0], p.pivot[1], p.pivot[2]) * pivotRotation * ret;
}

// ---------------------------------------------------------------------------------------------- camera

Camera::Camera()
    : world()
    , projection(eProjectionPerspective)
    , focal(50.)
    , hAperture(24.576)
    , vAperture(18.672)
    , nearPlane(0.1)
    , farPlane(10000.)
    , winRoll(0.)
{
    winTranslate[0] = winTranslate[1] = 0.;
    winScale[0] = winScale[1] = 1.;
}

Mat4
lookAt(const Mat4& world,
       const Vec3& target,
       LookAxisEnum axis)
{
    const Vec3 position(world.m[0][3], world.m[1][3], world.m[2][3]);
    const Vec3 d = target - position;
    const double flat = std::sqrt(d.x * d.x + d.z * d.z);

    if ( (flat == 0.) && (d.y == 0.) ) {
        return world;
    }
    // +Z to the target: turned about Y, then tilted about X
    const double toDegrees = 180. / 3.14159265358979323846;
    const double yaw = (flat > 0.) ? std::atan2(d.x, d.z) * toDegrees : 0.;
    const double pitch = -std::atan2(d.y, flat) * toDegrees;
    Mat4 r = Mat4::rotation(1, yaw) * Mat4::rotation(0, pitch);
    // the axis asked, brought onto +Z first
    switch (axis) {
    case eLookAxisMinusZ:
        r = r * Mat4::rotation(1, 180.);
        break;
    case eLookAxisPlusZ:
        break;
    case eLookAxisMinusY:
        r = r * Mat4::rotation(0, -90.);
        break;
    case eLookAxisPlusY:
        r = r * Mat4::rotation(0, 90.);
        break;
    case eLookAxisMinusX:
        r = r * Mat4::rotation(1, 90.);
        break;
    case eLookAxisPlusX:
        r = r * Mat4::rotation(1, -90.);
        break;
    }
    double size[3];
    for (int k = 0; k < 3; ++k) {
        size[k] = std::sqrt(world.m[0][k] * world.m[0][k] + world.m[1][k] * world.m[1][k] + world.m[2][k] * world.m[2][k]);
    }

    return Mat4::translation(position.x, position.y, position.z) * r * Mat4::scaling(size[0], size[1], size[2]);
}

bool
projectPoint(const Camera& camera,
             const RectI& format,
             const Vec3& p,
             double* x,
             double* y,
             double* distance)
{
    const double d = -p.z;

    *distance = d;
    // In units of half the width of the picture: the horizontal aperture is the width, whatever the height
    const double lens = (camera.hAperture != 0.) ? 2. * camera.focal / camera.hAperture : 0.;
    double nx, ny;
    if (camera.projection == eProjectionPerspective) {
        if (d <= 0.) {
            return false;
        }
        nx = lens * p.x / d;
        ny = lens * p.y / d;
    } else {
        nx = lens * p.x;
        ny = lens * p.y;
    }
    if (camera.winRoll != 0.) {
        const double c = std::cos( toRadians(camera.winRoll) );
        const double s = std::sin( toRadians(camera.winRoll) );
        const double rx = c * nx - s * ny;
        ny = s * nx + c * ny;
        nx = rx;
    }
    nx = ( (camera.winScale[0] != 0.) ? nx / camera.winScale[0] : nx ) - camera.winTranslate[0];
    ny = ( (camera.winScale[1] != 0.) ? ny / camera.winScale[1] : ny ) - camera.winTranslate[1];
    const double halfWidth = format.width() / 2.;
    *x = (format.x1 + format.x2) / 2. + nx * halfWidth;
    *y = (format.y1 + format.y2) / 2. + ny * halfWidth;

    return true;
}

// ---------------------------------------------------------------------------------------------- textures

void
Texture::fetch(int x,
               int y,
               float rgba[4]) const
{
    x = std::max( std::min(format.x1, bounds.x1), std::min(x, std::max(format.x2, bounds.x2) - 1) );
    y = std::max( std::min(format.y1, bounds.y1), std::min(y, std::max(format.y2, bounds.y2) - 1) );
    if ( !pixels || (x < bounds.x1) || (x >= bounds.x2) || (y < bounds.y1) || (y >= bounds.y2) ) {
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.f;

        return;
    }
    const float* p = pixels + ( (std::size_t)(y - bounds.y1) * bounds.width() + (x - bounds.x1) ) * nComps;
    switch (nComps) {
    case 4:
        rgba[0] = p[0];
        rgba[1] = p[1];
        rgba[2] = p[2];
        rgba[3] = p[3];
        break;
    case 3:
        rgba[0] = p[0];
        rgba[1] = p[1];
        rgba[2] = p[2];
        rgba[3] = 1.f;
        break;
    case 1:
        rgba[0] = rgba[1] = rgba[2] = 0.f;
        rgba[3] = p[0];
        break;
    default:
        rgba[0] = p[0];
        rgba[1] = (nComps > 1) ? p[1] : 0.f;
        rgba[2] = 0.f;
        rgba[3] = 1.f;
        break;
    }
}

namespace {
/// The weights of the pixels before, at, next and after for a position d in [0,1) between "at" and "next".
/// Returns the first and last + 1 of the weights that are used (0..4).
void
filterWeights(FilterEnum filter,
              double d,
              double w[4])
{
    const double d2 = d * d;
    const double d3 = d2 * d;

    switch (filter) {
    case eFilterImpulse:
        w[0] = 0.;
        w[1] = (d < 0.5) ? 1. : 0.;
        w[2] = (d < 0.5) ? 0. : 1.;
        w[3] = 0.;
        break;
    case eFilterBilinear:
        w[0] = 0.;
        w[1] = 1. - d;
        w[2] = d;
        w[3] = 0.;
        break;
    case eFilterCubic:
        w[0] = 0.;
        w[1] = 1. - 3. * d2 + 2. * d3;
        w[2] = 3. * d2 - 2. * d3;
        w[3] = 0.;
        break;
    case eFilterKeys:
        w[0] = (-d + 2. * d2 - d3) / 2.;
        w[1] = 1. + (-5. * d2 + 3. * d3) / 2.;
        w[2] = (d + 4. * d2 - 3. * d3) / 2.;
        w[3] = (-d2 + d3) / 2.;
        break;
    case eFilterSimon:
        w[0] = (-3. * d + 6. * d2 - 3. * d3) / 4.;
        w[1] = 1. + (-9. * d2 + 5. * d3) / 4.;
        w[2] = (3. * d + 6. * d2 - 5. * d3) / 4.;
        w[3] = (-3. * d2 + 3. * d3) / 4.;
        break;
    case eFilterRifman:
        w[0] = -d + 2. * d2 - d3;
        w[1] = 1. - 2. * d2 + d3;
        w[2] = d + d2 - d3;
        w[3] = -d2 + d3;
        break;
    case eFilterMitchell:
        w[0] = (1. - 9. * d + 15. * d2 - 7. * d3) / 18.;
        w[1] = (16. - 36. * d2 + 21. * d3) / 18.;
        w[2] = (1. + 9. * d + 27. * d2 - 21. * d3) / 18.;
        w[3] = (-6. * d2 + 7. * d3) / 18.;
        break;
    case eFilterParzen:
        w[0] = (1. - 3. * d + 3. * d2 - d3) / 6.;
        w[1] = (4. - 6. * d2 + 3. * d3) / 6.;
        w[2] = (1. + 3. * d + 3. * d2 - 3. * d3) / 6.;
        w[3] = d3 / 6.;
        break;
    case eFilterNotch:
    default:
        w[0] = (1. - 2. * d + d2) / 4.;
        w[1] = (2. - d2) / 4.;
        w[2] = (1. + 2. * d - d2) / 4.;
        w[3] = d2 / 4.;
        break;
    }
}
} // namespace

namespace {
/// The weight of a pixel at a distance t (in pixels) from the place that is sampled
inline double
filterKernel(FilterEnum filter,
             double t)
{
    double w[4];

    t = std::fabs(t);
    if (t < 1.) {
        filterWeights(filter, t, w);

        return w[1];
    } else if (t < 2.) {
        filterWeights(filter, t - 1., w);

        return w[0];
    }

    return 0.;
}

/// The most pixels of the texture that are read along an axis for one sample: past it, where the texture is
/// drawn more than 16 times smaller than it is, one pixel out of 2, 3... is read.
const int kMaxTaps = 32;

/// The filters are read as from a table of this many entries per pixel, as the application whose pictures these
/// must match does: the position in the texture is rounded to a step of the table, and a wider filter goes
/// through the table by a whole number of entries per pixel.
const int kFilterTable = 64;

struct Taps
{
    int index[kMaxTaps]; // the pixel to read
    int place[kMaxTaps]; // the pixel that the weight is for: not index past the edges
    double weight[kMaxTaps];
    int count;
};

/**
 * @brief The pixels to read along an axis and their weights (which sum to 1), for the position pos (the centre
 * of pixel i is at i + 0.5) and a filter made width times wider. Past the edge of lo..hi-1 the pixel of the edge is
 * repeated, or with blackOutside the index is lo - 1: a pixel that does not exist, which counts as black.
 **/
void
makeTaps(FilterEnum filter,
         double pos,
         double width,
         int lo,
         int hi,
         bool blackOutside,
         Taps* taps)
{
    const int nearest = (int)std::floor(pos);

    taps->count = 1;
    taps->place[0] = nearest;
    taps->index[0] = ( blackOutside && ( (nearest < lo) || (nearest >= hi) ) ) ? lo - 1 : std::max( lo, std::min(nearest, hi - 1) );
    taps->weight[0] = 1.;
    if (filter == eFilterImpulse) {
        return;
    }
    // The entries of the table from one pixel of the texture to the next
    const int entries = std::max( 1, std::min( kFilterTable, (int)std::floor(kFilterTable / width + 0.5) ) );
    const int radius = ( (filter == eFilterBilinear) || (filter == eFilterCubic) ) ? 1 : 2;
    const double reach = (double)radius * kFilterTable / entries;
    const int first = (int)std::floor(pos - reach - 0.5);
    const int last = (int)std::ceil(pos + reach - 0.5);
    const int step = (last - first) / kMaxTaps + 1;
    double sum = 0.;
    int count = 0;
    for (int i = first; i <= last && count < kMaxTaps; i += step) {
        const double entry = std::floor( (i + 0.5 - pos) * entries + 0.5 );
        const double w = filterKernel(filter, entry / kFilterTable);
        if (w == 0.) {
            continue;
        }
        taps->index[count] = ( blackOutside && ( (i < lo) || (i >= hi) ) ) ? lo - 1 : std::max( lo, std::min(i, hi - 1) );
        taps->place[count] = i;
        taps->weight[count] = w;
        ++count;
        sum += w;
    }
    if ( (count == 0) || (sum == 0.) ) {
        return;
    }
    taps->count = count;
    for (int i = 0; i < count; ++i) {
        taps->weight[i] /= sum;
    }
}
} // namespace

namespace {
/// Adds the pixel (px, py) of the texture, w times, to a premultiplied RGBA sum
inline void
addPixel(const Texture& t,
         int px,
         int py,
         double w,
         double sum[4])
{
    if ( (px < t.bounds.x1) || (px >= t.bounds.x2) || (py < t.bounds.y1) || (py >= t.bounds.y2) ) {
        return;
    }
    const float* p = t.pixels + ( (std::size_t)(py - t.bounds.y1) * t.bounds.width() + (px - t.bounds.x1) ) * t.nComps;
    switch (t.nComps) {
    case 4:
        sum[0] += w * p[0];
        sum[1] += w * p[1];
        sum[2] += w * p[2];
        sum[3] += w * p[3];
        break;
    case 3:
        sum[0] += w * p[0];
        sum[1] += w * p[1];
        sum[2] += w * p[2];
        sum[3] += w;
        break;
    case 1:
        sum[3] += w * p[0];
        break;
    default:
        sum[0] += w * p[0];
        sum[1] += w * p[1];
        sum[3] += w;
        break;
    }
}
} // namespace

void
Texture::sample(double u,
                double v,
                const double* duv,
                const TextureFilter& filter,
                float rgba[4]) const
{
    rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.f;
    if ( !pixels || bounds.isNull() || format.isNull() ) {
        return;
    }
    // The position in pixels; the centre of pixel i is at i + 0.5
    const double x = format.x1 + u * format.width();
    const double y = format.y1 + v * format.height();
    if ( !(std::fabs(x) < 1e9) || !(std::fabs(y) < 1e9) ) {
        // also NaN
        return;
    }
    // How many pixels of the texture one pixel of the picture covers, along each axis of the texture: along the
    // axis where it covers the most, as much as that coordinate changes from a pixel of the picture to its
    // neighbours; along the other, what gives the area in the texture of the pixel of the picture.
    double widthX = 1., widthY = 1.;
    // With alongRows: how much the position in the texture changes from a pixel of the picture to the next of its row
    double alongX = 0., alongY = 0.;
    const bool alongRows = filter.alongRows && duv && (filter.type != eFilterImpulse);
    if (alongRows) {
        alongX = duv[0] * format.width();
        alongY = duv[2] * format.height();
        if ( !(std::fabs(alongX) < 1e6) || !(std::fabs(alongY) < 1e6) ) {
            alongX = alongY = 0.; // also NaN
        }
        // The filter that is centred on the place sampled is as wide as the step along the row; the other one as
        // the step of its axis from a row of the picture to the next
        const bool rows = std::fabs(alongX) >= std::fabs(alongY);
        const double across = rows ? duv[3] * format.height() : duv[1] * format.width();
        const double along = rows ? alongX : alongY;
        ( rows ? widthX : widthY ) = std::fabs(along);
        ( rows ? widthY : widthX ) = std::fabs(across);
        widthX = (widthX > 1.) ? std::min(widthX, 1e6) : 1.; // also NaN
        widthY = (widthY > 1.) ? std::min(widthY, 1e6) : 1.;
    } else if (duv) {
        const double ux = duv[0] * format.width(), uy = duv[1] * format.width();
        const double vx = duv[2] * format.height(), vy = duv[3] * format.height();
        widthX = std::sqrt(ux * ux + uy * uy);
        widthY = std::sqrt(vx * vx + vy * vy);
        const double area = std::fabs(ux * vy - uy * vx);
        if (widthY >= widthX) {
            if (widthY > 0.) {
                widthX = area / widthY;
            }
        } else {
            widthY = area / widthX;
        }
        widthX = (widthX > 1.) ? std::min(widthX, 1e6) : 1.; // also NaN
        widthY = (widthY > 1.) ? std::min(widthY, 1e6) : 1.;
    }
    const int loX = std::min(format.x1, bounds.x1), hiX = std::max(format.x2, bounds.x2);
    const int loY = std::min(format.y1, bounds.y1), hiY = std::max(format.y2, bounds.y2);
    double sum[4] = {0., 0., 0., 0.};
    Taps tx, ty;
    if (!alongRows) {
        makeTaps(filter.type, x, widthX, loX, hiX, blackOutside, &tx);
        makeTaps(filter.type, y, widthY, loY, hiY, blackOutside, &ty);
        for (int j = 0; j < ty.count; ++j) {
            for (int i = 0; i < tx.count; ++i) {
                addPixel(*this, tx.index[i], ty.index[j], tx.weight[i] * ty.weight[j], sum);
            }
        }
    } else if ( std::fabs(alongX) >= std::fabs(alongY) ) {
        // The row of the picture goes mostly along the rows of the texture
        const double slope = (alongX != 0.) ? alongY / alongX : 0.;
        makeTaps(filter.type, x, widthX, loX, hiX, blackOutside, &tx);
        for (int i = 0; i < tx.count; ++i) {
            makeTaps(filter.type, y + slope * (tx.place[i] + 0.5 - x), widthY, loY, hiY, blackOutside, &ty);
            for (int j = 0; j < ty.count; ++j) {
                addPixel(*this, tx.index[i], ty.index[j], tx.weight[i] * ty.weight[j], sum);
            }
        }
    } else {
        const double slope = alongX / alongY;
        makeTaps(filter.type, y, widthY, loY, hiY, blackOutside, &ty);
        for (int j = 0; j < ty.count; ++j) {
            makeTaps(filter.type, x + slope * (ty.place[j] + 0.5 - y), widthX, loX, hiX, blackOutside, &tx);
            for (int i = 0; i < tx.count; ++i) {
                addPixel(*this, tx.index[i], ty.index[j], tx.weight[i] * ty.weight[j], sum);
            }
        }
    }
    rgba[0] = (float)sum[0];
    rgba[1] = (float)sum[1];
    rgba[2] = (float)sum[2];
    rgba[3] = (float)sum[3];
} // Texture::sample

// ---------------------------------------------------------------------------------------------- materials

void
TextureMaterial::shade(const SurfacePoint& point,
                       const TextureFilter& filter,
                       float rgba[4]) const
{
    if (_texture) {
        _texture->sample(point.u, point.v, point.duv, filter, rgba);
    } else {
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.f;
    }
}

ProjectionMaterial::ProjectionMaterial(const TextureConstPtr& texture,
                                       const Camera& camera,
                                       ProjectOnEnum projectOn,
                                       bool crop)
    : _texture(texture)
    , _camera(camera)
    , _worldToCamera()
    , _cameraPosition( camera.world.transformPoint( Vec3() ) )
    , _projectOn(projectOn)
    , _crop(crop)
{
    camera.world.inverse(&_worldToCamera);
}

void
ProjectionMaterial::shade(const SurfacePoint& point,
                          const TextureFilter& filter,
                          float rgba[4]) const
{
    rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.f;
    if ( !_texture || _texture->format.isNull() ) {
        return;
    }
    if (_projectOn != eProjectOnBoth) {
        // The side that is seen is the one that counts: it receives the image if it is turned towards the projector
        // (front) or away from it (back)
        const double towardsProjector = dot(point.normal, _cameraPosition - point.position);
        const bool front = point.facesCamera ? (towardsProjector > 0.) : (towardsProjector < 0.);
        if ( front != (_projectOn == eProjectOnFront) ) {
            return;
        }
    }
    double x, y, distance;
    if ( !projectPoint(_camera, _texture->format, _worldToCamera.transformPoint(point.position), &x, &y, &distance) ) {
        return;
    }
    const double u = ( x - _texture->format.x1 ) / _texture->format.width();
    const double v = ( y - _texture->format.y1 ) / _texture->format.height();
    if ( _crop && ( (u < 0.) || (u > 1.) || (v < 0.) || (v > 1.) ) ) {
        return;
    }
    // How much the place in the image changes from one pixel of the picture to the next
    double duv[4] = {0., 0., 0., 0.};
    for (int i = 0; i < 2; ++i) {
        double nx, ny, nd;
        const Vec3 next = point.position + ( (i == 0) ? point.dPdx : point.dPdy );
        if ( projectPoint(_camera, _texture->format, _worldToCamera.transformPoint(next), &nx, &ny, &nd) ) {
            duv[i] = (nx - x) / _texture->format.width();
            duv[2 + i] = (ny - y) / _texture->format.height();
        }
    }
    _texture->sample(u, v, duv, filter, rgba);
}

void
MergedMaterial::shade(const SurfacePoint& point,
                      const TextureFilter& filter,
                      float rgba[4]) const
{
    float a[4] = {0.f, 0.f, 0.f, 0.f};
    float b[4] = {0.f, 0.f, 0.f, 0.f};

    if ( _a && (_operation != eMaterialMergeNone) ) {
        _a->shade(point, filter, a);
    }
    if ( _b && (_operation != eMaterialMergeReplace) ) {
        _b->shade(point, filter, b);
    }
    for (int c = 0; c < 4; ++c) {
        switch (_operation) {
        case eMaterialMergeNone:
            rgba[c] = b[c];
            break;
        case eMaterialMergeReplace:
            rgba[c] = a[c];
            break;
        case eMaterialMergeOver:
            rgba[c] = a[c] + b[c] * (1.f - a[3]);
            break;
        case eMaterialMergeStencil:
            rgba[c] = b[c] * (1.f - a[3]);
            break;
        case eMaterialMergeMask:
            rgba[c] = b[c] * a[3];
            break;
        case eMaterialMergePlus:
            rgba[c] = a[c] + b[c];
            break;
        case eMaterialMergeMax:
            rgba[c] = std::max(a[c], b[c]);
            break;
        case eMaterialMergeMin:
        default:
            rgba[c] = std::min(a[c], b[c]);
            break;
        }
    }
}

// ---------------------------------------------------------------------------------------------- meshes

namespace {
/// Adds a grid of (columns + 1) x (rows + 1) vertices placed by a function of (u, v), and its triangles: each
/// square of the grid is cut in two along its diagonal from (0, 0) to (1, 1), or along the other one.
template <typename PLACE>
void
addGrid(Mesh* mesh,
        int rows,
        int columns,
        const PLACE& place,
        bool otherDiagonal = false)
{
    rows = std::max(1, rows);
    columns = std::max(1, columns);
    const unsigned int first = (unsigned int)mesh->positions.size();
    for (int j = 0; j <= rows; ++j) {
        for (int i = 0; i <= columns; ++i) {
            const double u = (double)i / columns;
            const double v = (double)j / rows;
            Vec3 position, normal;
            double tu = u, tv = v;
            place(u, v, &position, &normal, &tu, &tv);
            mesh->positions.push_back(position);
            mesh->normals.push_back(normal);
            mesh->uvs.push_back(tu);
            mesh->uvs.push_back(tv);
        }
    }
    const unsigned int stride = (unsigned int)columns + 1;
    for (int j = 0; j < rows; ++j) {
        for (int i = 0; i < columns; ++i) {
            const unsigned int v00 = first + (unsigned int)j * stride + (unsigned int)i;
            const unsigned int v10 = v00 + 1;
            const unsigned int v01 = v00 + stride;
            const unsigned int v11 = v01 + 1;
            const unsigned int quad[6] = {v00, v10, v11, v00, v11, v01};
            const unsigned int other[6] = {v00, v10, v01, v10, v11, v01};
            mesh->triangles.insert(mesh->triangles.end(), otherDiagonal ? other : quad, (otherDiagonal ? other : quad) + 6);
        }
    }
}

struct CardPlacer
{
    double width, height;
    int plane;

    void operator()(double u,
                    double v,
                    Vec3* position,
                    Vec3* normal,
                    double* /*tu*/,
                    double* /*tv*/) const
    {
        const double a = (u - 0.5) * width;
        const double b = (v - 0.5) * height;

        switch (plane) {
        case 1: // YZ: the image runs along +Z, its top is +Y
            *position = Vec3(0., b, a);
            *normal = Vec3(-1., 0., 0.);
            break;
        case 2: // ZX: the image runs along +X, its top is +Z
            *position = Vec3(a, 0., b);
            *normal = Vec3(0., -1., 0.);
            break;
        default: // XY
            *position = Vec3(a, b, 0.);
            *normal = Vec3(0., 0., 1.);
            break;
        }
    }
};

/// The texture coordinate of a place that is at t (0 to 1) around or along an object, when the image covers
/// only a part (extent, of full) of the turn or of the height, about its middle
inline double
extentCoordinate(double t,
                 double extent,
                 double full)
{
    return (extent > 0.) ? 0.5 + (t - 0.5) * full / extent : t;
}

struct SpherePlacer
{
    double radius, uExtent, vExtent;

    void operator()(double u,
                    double v,
                    Vec3* position,
                    Vec3* normal,
                    double* tu,
                    double* tv) const
    {
        // from the front (+Z) towards +X, and from the bottom to the top
        const double longitude = toRadians(u * 360.);
        const double latitude = toRadians( (v - 0.5) * 180. );
        const double c = std::cos(latitude);

        *normal = Vec3( c * std::sin(longitude), std::sin(latitude), c * std::cos(longitude) );
        *position = *normal * radius;
        *tu = extentCoordinate(u, uExtent, 360.);
        *tv = extentCoordinate(v, vExtent, 180.);
    }
};

struct CylinderPlacer
{
    double radius, height, uExtent;

    void operator()(double u,
                    double v,
                    Vec3* position,
                    Vec3* normal,
                    double* tu,
                    double* /*tv*/) const
    {
        const double angle = toRadians(u * 360.); // as the sphere

        *normal = Vec3( std::sin(angle), 0., std::cos(angle) );
        *position = Vec3( radius * normal->x, (v - 0.5) * height, radius * normal->z );
        *tu = extentCoordinate(u, uExtent, 360.);
    }
};

/// A disc that closes a cylinder at height y, facing up (direction 1) or down (-1)
struct DiscPlacer
{
    double radius, y;
    int direction;

    void operator()(double u,
                    double v,
                    Vec3* position,
                    Vec3* normal,
                    double* tu,
                    double* tv) const
    {
        const double angle = toRadians( (u - 0.5) * 360. ) * direction;
        const double r = radius * v;

        *normal = Vec3(0., direction, 0.);
        *position = Vec3(r * std::sin(angle), y, -r * std::cos(angle) * direction * direction);
        *tu = 0.5 + 0.5 * v * std::sin(angle);
        *tv = 0.5 - 0.5 * v * std::cos(angle) * direction;
    }
};

/// One face of a box: a card moved to the face
struct FacePlacer
{
    Vec3 origin, du, dv, normal;

    void operator()(double u,
                    double v,
                    Vec3* position,
                    Vec3* n,
                    double* /*tu*/,
                    double* /*tv*/) const
    {
        *position = origin + du * u + dv * v;
        *n = normal;
    }
};
} // namespace

std::shared_ptr<Mesh>
Mesh::makeCard(double width,
               double height,
               int rows,
               int columns,
               int plane)
{
    std::shared_ptr<Mesh> mesh = std::make_shared<Mesh>();
    CardPlacer placer;

    placer.width = width;
    placer.height = height;
    placer.plane = plane;
    addGrid(mesh.get(), rows, columns, placer);

    return mesh;
}

std::shared_ptr<Mesh>
Mesh::makeSphere(double radius,
                 int rows,
                 int columns,
                 double uExtent,
                 double vExtent)
{
    std::shared_ptr<Mesh> mesh = std::make_shared<Mesh>();
    SpherePlacer placer;

    placer.radius = radius;
    placer.uExtent = uExtent;
    placer.vExtent = vExtent;
    addGrid(mesh.get(), std::max(2, rows), std::max(3, columns), placer, true);

    return mesh;
}

std::shared_ptr<Mesh>
Mesh::makeCube(const Vec3& lo,
               const Vec3& hi,
               int rows,
               int columns)
{
    std::shared_ptr<Mesh> mesh = std::make_shared<Mesh>();
    const Vec3 size = hi - lo;
    const Vec3 x(size.x, 0., 0.), y(0., size.y, 0.), z(0., 0., size.z);
    // origin, u direction, v direction and normal of the 6 faces: front (+Z), back, right (+X), left, top, bottom
    const FacePlacer faces[6] = {
        { Vec3(lo.x, lo.y, hi.z), x, y, Vec3(0., 0., 1.) },
        { Vec3(hi.x, lo.y, lo.z), x * -1., y, Vec3(0., 0., -1.) },
        { Vec3(hi.x, lo.y, hi.z), z * -1., y, Vec3(1., 0., 0.) },
        { Vec3(lo.x, lo.y, lo.z), z, y, Vec3(-1., 0., 0.) },
        { Vec3(lo.x, hi.y, hi.z), x, z * -1., Vec3(0., 1., 0.) },
        { Vec3(lo.x, lo.y, lo.z), x, z, Vec3(0., -1., 0.) }
    };

    for (int f = 0; f < 6; ++f) {
        addGrid(mesh.get(), rows, columns, faces[f]);
    }

    return mesh;
}

namespace {
// The next number of an .obj line, or false at its end
bool
objNumber(const char*& p,
          double* value)
{
    char* end = 0;

    *value = std::strtod(p, &end);
    if (end == p) {
        return false;
    }
    p = end;

    return true;
}

// An index of an .obj face: from 1, or from the end if negative; 0 if there is none or it is out of range
int
objIndex(long i,
         std::size_t count)
{
    if (i < 0) {
        i += (long)count + 1;
    }

    return ( (i >= 1) && (i <= (long)count) ) ? (int)i : 0;
}
} // namespace

std::shared_ptr<Mesh>
Mesh::readObj(const std::string& path)
{
    std::ifstream file( path.c_str() );

    if (!file) {
        throw std::runtime_error("Cannot open " + path);
    }
    std::vector<Vec3> points, normals;
    std::vector<double> uvs;
    std::shared_ptr<Mesh> mesh = std::make_shared<Mesh>();
    // the corners already made: point, texture coordinate, normal -> vertex
    std::map<std::pair<int, std::pair<int, int> >, unsigned int> made;
    std::vector<int> pointOf; // the point of each vertex that has no normal of its own, 0 for the others
    std::vector<unsigned int> corners;
    std::string line;
    while ( std::getline(file, line) ) {
        const char* p = line.c_str();
        while ( (*p == ' ') || (*p == '\t') ) {
            ++p;
        }
        const bool isPoint = (p[0] == 'v') && ( (p[1] == ' ') || (p[1] == '\t') );
        const bool isNormal = (p[0] == 'v') && (p[1] == 'n') && ( (p[2] == ' ') || (p[2] == '\t') );
        const bool isUV = (p[0] == 'v') && (p[1] == 't') && ( (p[2] == ' ') || (p[2] == '\t') );
        if (isPoint || isNormal || isUV) {
            p += isPoint ? 1 : 2;
            double v[3] = { 0., 0., 0. };
            for (int i = 0; i < 3 && objNumber(p, &v[i]); ++i) {
            }
            if (isPoint) {
                points.push_back( Vec3(v[0], v[1], v[2]) );
            } else if (isNormal) {
                normals.push_back( Vec3(v[0], v[1], v[2]) );
            } else {
                uvs.push_back(v[0]);
                uvs.push_back(v[1]);
            }
        } else if ( (p[0] == 'f') && ( (p[1] == ' ') || (p[1] == '\t') ) ) {
            ++p;
            corners.clear();
            for (;; ) {
                // point[/[texture][/normal]]
                char* end = 0;
                long index[3] = { 0, 0, 0 };
                index[0] = std::strtol(p, &end, 10);
                if (end == p) {
                    break;
                }
                p = end;
                for (int i = 1; i < 3 && *p == '/'; ++i) {
                    ++p;
                    index[i] = std::strtol(p, &end, 10);
                    p = end;
                }
                const int ip = objIndex( index[0], points.size() );
                const int it = objIndex(index[1], uvs.size() / 2);
                const int in = objIndex( index[2], normals.size() );
                if (!ip) {
                    continue;
                }
                const std::pair<int, std::pair<int, int> > key( ip, std::make_pair(it, in) );
                std::map<std::pair<int, std::pair<int, int> >, unsigned int>::const_iterator found = made.find(key);
                if ( found != made.end() ) {
                    corners.push_back(found->second);
                    continue;
                }
                const unsigned int vertex = (unsigned int)mesh->positions.size();
                mesh->positions.push_back(points[ip - 1]);
                mesh->normals.push_back( in ? normals[in - 1] : Vec3(0., 0., 0.) );
                mesh->uvs.push_back(it ? uvs[2 * (it - 1)] : 0.);
                mesh->uvs.push_back(it ? uvs[2 * (it - 1) + 1] : 0.);
                pointOf.push_back(in ? 0 : ip);
                made[key] = vertex;
                corners.push_back(vertex);
            }
            for (std::size_t i = 2; i < corners.size(); ++i) {
                mesh->triangles.push_back(corners[0]);
                mesh->triangles.push_back(corners[i - 1]);
                mesh->triangles.push_back(corners[i]);
            }
        }
    }
    if ( mesh->triangles.empty() ) {
        throw std::runtime_error("No face in " + path + " (a Wavefront .obj file is expected)");
    }
    // The corners without a normal: the mean of the normals of the faces around their point, larger faces counting more
    std::vector<Vec3> around( points.size() + 1, Vec3(0., 0., 0.) );
    bool missing = false;
    for (std::size_t t = 0; t + 2 < mesh->triangles.size(); t += 3) {
        const unsigned int* v = &mesh->triangles[t];
        if (!pointOf[v[0]] && !pointOf[v[1]] && !pointOf[v[2]]) {
            continue;
        }
        missing = true;
        const Vec3 n = cross(mesh->positions[v[1]] - mesh->positions[v[0]], mesh->positions[v[2]] - mesh->positions[v[0]]);
        for (int i = 0; i < 3; ++i) {
            if (pointOf[v[i]]) {
                around[pointOf[v[i]]] = around[pointOf[v[i]]] + n;
            }
        }
    }
    for (std::size_t i = 0; i < mesh->normals.size(); ++i) {
        Vec3 n = (missing && pointOf[i]) ? around[pointOf[i]] : mesh->normals[i];
        const double length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        mesh->normals[i] = (length > 0.) ? n * (1. / length) : Vec3(0., 0., 1.);
    }

    return mesh;
} // Mesh::readObj

std::shared_ptr<Mesh>
Mesh::makeCylinder(double radius,
                   double height,
                   int rows,
                   int columns,
                   double uExtent,
                   bool closeTop,
                   bool closeBottom)
{
    std::shared_ptr<Mesh> mesh = std::make_shared<Mesh>();
    CylinderPlacer side;

    side.radius = radius;
    side.height = height;
    side.uExtent = uExtent;
    columns = std::max(3, columns);
    addGrid(mesh.get(), rows, columns, side);
    for (int end = 0; end < 2; ++end) {
        if (end == 0 ? closeTop : closeBottom) {
            DiscPlacer disc;
            disc.radius = radius;
            disc.direction = (end == 0) ? 1 : -1;
            disc.y = disc.direction * height / 2.;
            addGrid(mesh.get(), 1, columns, disc);
        }
    }

    return mesh;
}

void
Scene::append(const Scene& other)
{
    objects.insert( objects.end(), other.objects.begin(), other.objects.end() );
}

void
Scene::transform(const Mat4& m)
{
    for (std::size_t i = 0; i < objects.size(); ++i) {
        objects[i].world = m * objects[i].world;
    }
}

// ---------------------------------------------------------------------------------------------- renderer

namespace {
/// A corner of a triangle in the space of the camera, then in the picture
struct Corner
{
    Vec3 camera;   // in the space of the camera
    Vec3 position; // in the scene
    Vec3 normal;   // in the scene, not normalised
    double u, v;
    // In the picture. q is what the values of the corners are weighted by to be right in perspective: 1 / distance
    // for a perspective camera, 1 for an orthographic one.
    double x, y, distance, q;
};

Corner
mix(const Corner& a,
    const Corner& b,
    double t)
{
    Corner ret;

    ret.camera = a.camera + (b.camera - a.camera) * t;
    ret.position = a.position + (b.position - a.position) * t;
    ret.normal = a.normal + (b.normal - a.normal) * t;
    ret.u = a.u + (b.u - a.u) * t;
    ret.v = a.v + (b.v - a.v) * t;
    ret.x = ret.y = ret.distance = ret.q = 0.;

    return ret;
}

/// Keeps the part of a convex polygon whose distance to the camera is on the right side of a plane
void
clipPolygon(std::vector<Corner>* polygon,
            double plane,
            bool keepBeyond,
            std::vector<Corner>* scratch)
{
    scratch->clear();
    const std::size_t n = polygon->size();
    for (std::size_t i = 0; i < n; ++i) {
        const Corner& a = (*polygon)[i];
        const Corner& b = (*polygon)[(i + 1) % n];
        const double da = -a.camera.z - plane;
        const double db = -b.camera.z - plane;
        const bool ina = keepBeyond ? (da >= 0.) : (da <= 0.);
        const bool inb = keepBeyond ? (db >= 0.) : (db <= 0.);
        if (ina) {
            scratch->push_back(a);
        }
        if (ina != inb) {
            // from the corner that is kept: two faces that share the edge cut it at the very same point
            scratch->push_back( ina ? mix( a, b, da / (da - db) ) : mix( b, a, db / (db - da) ) );
        }
    }
    polygon->swap(*scratch);
}

struct Triangle
{
    Corner c[3];
    const Material* material;
    Vec3 normal; // of the face, in the scene, towards its front
    bool facesCamera;
    int object;
    // The pixels whose centre may be in the triangle
    int x1, y1, x2, y2;
    // 1 / twice the signed area in the picture
    double invArea;
    // How much the weights of the corners a and b change from one pixel to the next, along x then y
    double dwa[2], dwb[2];
    // The edge opposite each corner: a point (ex, ey) of it, its direction, and on which side the triangle is.
    // Two triangles that share an edge have the same point and direction, and opposite sides: a pixel centre
    // is then in one of the two and one only, even on the edge.
    double ex[3], ey[3], edx[3], edy[3], eside[3];
};

/// What a surface puts in a pixel
struct Fragment
{
    float rgba[4];
    float distance;
    int next; // the next fragment of the same pixel, -1 for none
    unsigned int samples; // the samples of the pixel that the surface covers, one bit each
    float nearest; // the distance that the depth of the pixel takes: of the nearest sample if only some are covered
};

/// What else is kept of a fragment when the position, the normal or the motion is asked for
struct FragmentPoint
{
    float position[3];
    float normal[3];
    float motion[2];
};

inline double
edge(double ax,
     double ay,
     double bx,
     double by,
     double px,
     double py)
{
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax);
}
} // namespace

struct PreparedScene::Implementation
{
    std::vector<Triangle> triangles;
    std::vector<MaterialConstPtr> materials; // keeps them alive
    RectI bounds;
    bool perspective;
    // For the motion: where each object of the scene is (all of them, drawn or not), and the camera
    std::vector<Mat4> objectWorld;
    Mat4 worldToCamera;
    Camera camera;
    RectI format;
    bool valid; // the camera can be looked through

    Implementation()
        : triangles(), materials(), bounds(), perspective(true), objectWorld(), worldToCamera(), camera(), format(), valid(false)
    {
    }
};

PreparedScene::PreparedScene(const Scene& scene,
                             const Camera& camera,
                             const RectI& format)
    : _imp(new Implementation)
{
    Mat4 worldToCamera;

    _imp->perspective = (camera.projection == eProjectionPerspective);
    if ( !camera.world.inverse(&worldToCamera) || format.isNull() ) {
        return;
    }
    _imp->valid = true;
    _imp->worldToCamera = worldToCamera;
    _imp->camera = camera;
    _imp->format = format;
    _imp->objectWorld.resize( scene.objects.size() );
    for (std::size_t o = 0; o < scene.objects.size(); ++o) {
        _imp->objectWorld[o] = scene.objects[o].world;
    }
    const double nearPlane = _imp->perspective ? std::max(camera.nearPlane, 1e-9) : camera.nearPlane;
    std::vector<Corner> polygon, scratch;
    std::vector<Corner> corners;
    bool first = true;
    for (std::size_t o = 0; o < scene.objects.size(); ++o) {
        const Object& object = scene.objects[o];
        if (!object.mesh || !object.material) {
            continue;
        }
        const Mesh& mesh = *object.mesh;
        _imp->materials.push_back(object.material);
        // every vertex once. A normal is turned by the transpose of the inverse of the matrix of the object, so
        // that it stays square to the surface when the object is stretched.
        Mat4 worldInverse;
        const bool hasNormals = ( mesh.normals.size() == mesh.positions.size() ) && object.world.inverse(&worldInverse);
        corners.resize( mesh.positions.size() );
        for (std::size_t i = 0; i < corners.size(); ++i) {
            Corner& c = corners[i];
            c.position = object.world.transformPoint(mesh.positions[i]);
            if (hasNormals) {
                const Vec3& n = mesh.normals[i];
                c.normal = Vec3(worldInverse.m[0][0] * n.x + worldInverse.m[1][0] * n.y + worldInverse.m[2][0] * n.z,
                                worldInverse.m[0][1] * n.x + worldInverse.m[1][1] * n.y + worldInverse.m[2][1] * n.z,
                                worldInverse.m[0][2] * n.x + worldInverse.m[1][2] * n.y + worldInverse.m[2][2] * n.z);
            }
            c.camera = worldToCamera.transformPoint(c.position);
            c.u = mesh.uvs[2 * i];
            c.v = mesh.uvs[2 * i + 1];
        }
        for (std::size_t t = 0; t + 2 < mesh.triangles.size(); t += 3) {
            polygon.clear();
            for (int k = 0; k < 3; ++k) {
                polygon.push_back(corners[mesh.triangles[t + k]]);
            }
            const Vec3 normal = cross(polygon[1].position - polygon[0].position, polygon[2].position - polygon[0].position);
            if (!hasNormals) {
                // a mesh without normals: those of its faces
                for (int k = 0; k < 3; ++k) {
                    polygon[k].normal = normal;
                }
            }
            // Only the near plane cuts the objects: what is past the far plane is drawn all the same
            clipPolygon(&polygon, nearPlane, true, &scratch);
            if (polygon.size() < 3) {
                continue;
            }
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                Corner& c = polygon[i];
                projectPoint(camera, format, c.camera, &c.x, &c.y, &c.distance);
                c.q = _imp->perspective ? 1. / c.distance : 1.;
            }
            for (std::size_t i = 1; i + 1 < polygon.size(); ++i) {
                Triangle tri;
                tri.c[0] = polygon[0];
                tri.c[1] = polygon[i];
                tri.c[2] = polygon[i + 1];
                const double area = edge(tri.c[0].x, tri.c[0].y, tri.c[1].x, tri.c[1].y, tri.c[2].x, tri.c[2].y);
                if ( (area == 0.) || (area != area) ) {
                    continue;
                }
                tri.invArea = 1. / area;
                tri.dwa[0] = -(tri.c[2].y - tri.c[1].y) * tri.invArea;
                tri.dwa[1] = (tri.c[2].x - tri.c[1].x) * tri.invArea;
                tri.dwb[0] = -(tri.c[0].y - tri.c[2].y) * tri.invArea;
                tri.dwb[1] = (tri.c[0].x - tri.c[2].x) * tri.invArea;
                for (int k = 0; k < 3; ++k) {
                    const Corner& p0 = tri.c[(k + 1) % 3];
                    const Corner& p1 = tri.c[(k + 2) % 3];
                    const bool swapped = (p1.x < p0.x) || ( (p1.x == p0.x) && (p1.y < p0.y) );
                    const Corner& from = swapped ? p1 : p0;
                    const Corner& to = swapped ? p0 : p1;
                    tri.ex[k] = from.x;
                    tri.ey[k] = from.y;
                    tri.edx[k] = to.x - from.x;
                    tri.edy[k] = to.y - from.y;
                    tri.eside[k] = ( swapped != (area < 0.) ) ? -1. : 1.;
                }
                tri.facesCamera = area > 0.;
                tri.material = object.material.get();
                tri.normal = normal;
                tri.object = (int)o;
                const double minX = std::min( tri.c[0].x, std::min(tri.c[1].x, tri.c[2].x) );
                const double maxX = std::max( tri.c[0].x, std::max(tri.c[1].x, tri.c[2].x) );
                const double minY = std::min( tri.c[0].y, std::min(tri.c[1].y, tri.c[2].y) );
                const double maxY = std::max( tri.c[0].y, std::max(tri.c[1].y, tri.c[2].y) );
                // far outside of what an int holds: the picture is never that large
                if ( (maxX < -1e9) || (minX > 1e9) || (maxY < -1e9) || (minY > 1e9) ) {
                    continue;
                }
                // the pixels whose centre (i + 0.5) is between the two
                tri.x1 = (int)std::ceil(std::max(minX, -1e9) - 0.5);
                tri.x2 = (int)std::floor(std::min(maxX, 1e9) - 0.5) + 1;
                tri.y1 = (int)std::ceil(std::max(minY, -1e9) - 0.5);
                tri.y2 = (int)std::floor(std::min(maxY, 1e9) - 0.5) + 1;
                if ( (tri.x1 >= tri.x2) || (tri.y1 >= tri.y2) ) {
                    continue;
                }
                const RectI box(tri.x1, tri.y1, tri.x2, tri.y2);
                if (first) {
                    _imp->bounds = box;
                    first = false;
                } else {
                    _imp->bounds.merge(box);
                }
                _imp->triangles.push_back(tri);
            }
        }
    }
}

PreparedScene::~PreparedScene()
{
}

const RectI&
PreparedScene::getBounds() const
{
    return _imp->bounds;
}

bool
PreparedScene::sameFaces(const PreparedScene& other) const
{
    const std::vector<Triangle>& a = _imp->triangles;
    const std::vector<Triangle>& b = other._imp->triangles;

    if ( ( a.size() != b.size() ) || (_imp->perspective != other._imp->perspective) ) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if ( (a[i].object != b[i].object) || (a[i].facesCamera != b[i].facesCamera) ||
             (std::memcmp( a[i].c, b[i].c, sizeof(a[i].c) ) != 0) ) {
            return false;
        }
    }

    return true;
}

bool
PreparedScene::render(const RectI& roi,
                      const RenderSettings& settings,
                      float* rgba,
                      float* depth,
                      bool (*aborted)(void*),
                      void* abortedData) const
{
    RenderOutputs outputs;

    outputs.depth = depth;

    return render(roi, settings, rgba, outputs, aborted, abortedData);
}

bool
PreparedScene::render(const RectI& roi,
                      const RenderSettings& settings,
                      float* rgba,
                      const RenderOutputs& outputs,
                      bool (*aborted)(void*),
                      void* abortedData) const
{
    const int width = roi.width();
    const int height = roi.height();

    if ( (width <= 0) || (height <= 0) ) {
        return true;
    }
    float* const depth = outputs.depth;
    const std::size_t nPixels = (std::size_t)width * height;
    std::fill(rgba, rgba + nPixels * 4, 0.f);
    if (depth) {
        std::fill(depth, depth + nPixels, 0.f);
    }
    if (outputs.position) {
        std::fill(outputs.position, outputs.position + nPixels * 3, 0.f);
    }
    if (outputs.normal) {
        std::fill(outputs.normal, outputs.normal + nPixels * 3, 0.f);
    }
    if (outputs.motion) {
        std::fill(outputs.motion, outputs.motion + nPixels * 2, 0.f);
    }
    if ( !roi.intersects(_imp->bounds) ) {
        return true;
    }
    // The position, the normal and the motion of each fragment are kept only if one of them is asked for
    const bool wantPoints = outputs.position || outputs.normal || outputs.motion;
    std::vector<FragmentPoint> points;
    // The motion: each object goes with its place in the scene to where it is at the other time, and is seen
    // there by the camera of that time
    const Implementation* const other = ( outputs.motion && outputs.motionTo && outputs.motionTo->_imp->valid &&
                                          ( outputs.motionTo->_imp->objectWorld.size() == _imp->objectWorld.size() ) ) ? outputs.motionTo->_imp.get() : NULL;
    std::vector<Mat4> toOtherCamera;
    std::vector<char> moves;
    if (other) {
        toOtherCamera.resize( _imp->objectWorld.size() );
        moves.resize(_imp->objectWorld.size(), 0);
        for (std::size_t o = 0; o < toOtherCamera.size(); ++o) {
            Mat4 inverse;
            if ( _imp->objectWorld[o].inverse(&inverse) ) {
                toOtherCamera[o] = other->worldToCamera * other->objectWorld[o] * inverse;
                moves[o] = 1;
            }
        }
    }
    // The fragments of each pixel, as a chain from the last one added
    std::vector<int> heads(nPixels, -1);
    std::vector<Fragment> fragments;
    // The distance of the nearest opaque surface found so far: what is behind it is not looked at
    std::vector<float> opaque( nPixels, std::numeric_limits<float>::infinity() );
    const bool perspective = _imp->perspective;
    const double centre[2] = { 0.5, 0.5 };
    const double* const samples = settings.samples ? settings.samples : centre;
    const int nSamples = settings.samples ? std::max( 1, std::min(settings.nSamples, 32) ) : 1;
    const unsigned int allSamples = (nSamples == 32) ? 0xffffffffu : ( (1u << nSamples) - 1u );
    const int around = (nSamples > 1) ? 1 : 0;
    bool partly = false; // a surface covers some samples of a pixel and not others
    SurfacePoint point;
    int sinceAbortCheck = 0;
    for (std::size_t t = 0; t < _imp->triangles.size(); ++t) {
        const Triangle& tri = _imp->triangles[t];
        // the pixels of the triangle are those whose centre may be in it: one more around for the other samples
        const int x1 = std::max(tri.x1 - around, roi.x1);
        const int x2 = std::min(tri.x2 + around, roi.x2);
        const int y1 = std::max(tri.y1 - around, roi.y1);
        const int y2 = std::min(tri.y2 + around, roi.y2);
        if ( (x1 >= x2) || (y1 >= y2) ) {
            continue;
        }
        sinceAbortCheck += (x2 - x1) * (y2 - y1);
        if (aborted && (sinceAbortCheck > 65536) ) {
            sinceAbortCheck = 0;
            if ( aborted(abortedData) ) {
                return false;
            }
        }
        const Corner& a = tri.c[0];
        const Corner& b = tri.c[1];
        const Corner& c = tri.c[2];
        point.normal = tri.normal;
        point.facesCamera = tri.facesCamera;
        // The motion is that of the corners of the face (measured on Nuke: a face that turns in depth has the
        // vectors of its corners spread over it, not the vector of each of its points)
        double cornerMotion[3][2];
        bool triMoves = other && moves[tri.object];
        for (int k = 0; k < 3 && triMoves; ++k) {
            const Corner& corner = tri.c[k];
            double x2, y2, distance2;
            if ( !projectPoint(other->camera, other->format, toOtherCamera[tri.object].transformPoint(corner.position), &x2, &y2, &distance2) ) {
                triMoves = false;
                break;
            }
            if (outputs.motionType == eMotionVectorClassic) {
                // the place at the other time is not divided by its own distance but by that of the frame;
                // the places are counted from the centre of the first pixel
                const double w1 = perspective ? corner.distance : 1.;
                const double w2 = other->perspective ? distance2 : 1.;
                const double ratio = (w1 != 0.) ? w2 / w1 : 1.;
                cornerMotion[k][0] = ( (x2 - 0.5) * ratio - (corner.x - 0.5) ) * outputs.motionScale;
                cornerMotion[k][1] = ( (y2 - 0.5) * ratio - (corner.y - 0.5) ) * outputs.motionScale;
            } else {
                cornerMotion[k][0] = (x2 - corner.x) * outputs.motionScale;
                cornerMotion[k][1] = (y2 - corner.y) * outputs.motionScale;
            }
        }
        // u = U / q with U and q linear in the picture: how much U, V, the position * q and q change from one
        // pixel to the next, along x then y
        double dU[2], dV[2], dQ[2];
        Vec3 dP[2];
        for (int i = 0; i < 2; ++i) {
            const double ga = tri.dwa[i] * a.q;
            const double gb = tri.dwb[i] * b.q;
            const double gc = -(tri.dwa[i] + tri.dwb[i]) * c.q;
            dQ[i] = ga + gb + gc;
            dU[i] = ga * a.u + gb * b.u + gc * c.u;
            dV[i] = ga * a.v + gb * b.v + gc * c.v;
            dP[i] = a.position * ga + b.position * gb + c.position * gc;
        }
        for (int y = y1; y < y2; ++y) {
            for (int x = x1; x < x2; ++x) {
                // On which side of each edge a sample of the pixel is: positive inside. On an edge, the sample
                // is in the triangle that is on the positive side of the direction of the edge.
                double e[3];
                unsigned int covered = 0;
                int first = -1;
                double nearest = std::numeric_limits<double>::infinity();
                for (int s = 0; s < nSamples; ++s) {
                    bool inside = true;
                    for (int k = 0; k < 3; ++k) {
                        e[k] = tri.eside[k] * ( tri.edx[k] * (y + samples[2 * s + 1] - tri.ey[k]) - tri.edy[k] * (x + samples[2 * s] - tri.ex[k]) );
                        if ( (e[k] < 0.) || ( (e[k] == 0.) && (tri.eside[k] < 0.) ) ) {
                            inside = false;
                            break;
                        }
                    }
                    if (inside) {
                        covered |= 1u << s;
                        if (first < 0) {
                            first = s;
                        }
                        const double sumHere = e[0] + e[1] + e[2];
                        if ( (nSamples > 1) && (sumHere > 0.) ) {
                            // how far the surface is at this sample
                            if (perspective) {
                                const double qHere = (e[0] * a.q + e[1] * b.q + e[2] * c.q) / sumHere;
                                if (qHere > 0.) {
                                    nearest = std::min(nearest, 1. / qHere);
                                }
                            } else {
                                nearest = std::min(nearest, (e[0] * a.distance + e[1] * b.distance + e[2] * c.distance) / sumHere);
                            }
                        }
                    }
                }
                if (!covered) {
                    continue;
                }
                // where the surface is looked at, in the picture
                double px = x + 0.5;
                double py = y + 0.5;
                if (nSamples > 1) {
                    // The surface is looked at once, where the first sample that it covers is
                    px = x + samples[2 * first];
                    py = y + samples[2 * first + 1];
                    partly = partly || (covered != allSamples);
                    for (int k = 0; k < 3; ++k) {
                        e[k] = tri.eside[k] * ( tri.edx[k] * (py - tri.ey[k]) - tri.edy[k] * (px - tri.ex[k]) );
                    }
                }
                const double sum = e[0] + e[1] + e[2];
                if ( !(sum > 0.) ) {
                    continue;
                }
                // the weights of the three corners
                const double wa = e[0] / sum;
                const double wb = e[1] / sum;
                const double wc = e[2] / sum;
                const double qa = wa * a.q;
                const double qb = wb * b.q;
                const double qc = wc * c.q;
                const double q = qa + qb + qc;
                if (q <= 0.) {
                    continue;
                }
                const double distance = perspective ? 1. / q : (wa * a.distance + wb * b.distance + wc * c.distance);
                const std::size_t pixel = (std::size_t)(y - roi.y1) * width + (x - roi.x1);
                if (distance >= opaque[pixel]) {
                    continue;
                }
                const double inv = 1. / q;
                point.u = (qa * a.u + qb * b.u + qc * c.u) * inv;
                point.v = (qa * a.v + qb * b.v + qc * c.v) * inv;
                point.position = (a.position * qa + b.position * qb + c.position * qc) * inv;
                for (int i = 0; i < 2; ++i) {
                    point.duv[i] = (dU[i] - point.u * dQ[i]) * inv;
                    point.duv[2 + i] = (dV[i] - point.v * dQ[i]) * inv;
                }
                point.dPdx = (dP[0] - point.position * dQ[0]) * inv;
                point.dPdy = (dP[1] - point.position * dQ[1]) * inv;
                Fragment f;
                tri.material->shade(point, settings.filter, f.rgba);
                f.distance = (float)distance;
                f.samples = covered;
                f.nearest = ( (covered == allSamples) || (nearest > distance) ) ? f.distance : (float)nearest;
                FragmentPoint fp = FragmentPoint();
                if (wantPoints) {
                    fp.position[0] = (float)point.position.x;
                    fp.position[1] = (float)point.position.y;
                    fp.position[2] = (float)point.position.z;
                    // the normals of the corners, right in perspective as the rest, then of length 1
                    const Vec3 n = (a.normal * qa + b.normal * qb + c.normal * qc) * inv;
                    const double length = std::sqrt( dot(n, n) );
                    const double invLength = (length > 0.) ? 1. / length : 0.;
                    fp.normal[0] = (float)(n.x * invLength);
                    fp.normal[1] = (float)(n.y * invLength);
                    fp.normal[2] = (float)(n.z * invLength);
                    // the motion of the three corners, right in perspective as the rest
                    fp.motion[0] = triMoves ? (float)( (qa * cornerMotion[0][0] + qb * cornerMotion[1][0] + qc * cornerMotion[2][0]) * inv ) : 0.f;
                    fp.motion[1] = triMoves ? (float)( (qa * cornerMotion[0][1] + qb * cornerMotion[1][1] + qc * cornerMotion[2][1]) * inv ) : 0.f;
                }
                if (!settings.transparency) {
                    // The surface hides what is behind it whatever its alpha
                    f.rgba[3] = 1.f;
                    if (covered == allSamples) {
                        opaque[pixel] = f.distance;
                        if (!partly && (heads[pixel] >= 0) ) {
                            // the pixel has one fragment, the nearest
                            f.next = -1;
                            fragments[heads[pixel]] = f;
                            if (wantPoints) {
                                points[heads[pixel]] = fp;
                            }
                            continue;
                        }
                    }
                } else if ( (f.rgba[0] == 0.f) && (f.rgba[1] == 0.f) && (f.rgba[2] == 0.f) && (f.rgba[3] == 0.f) ) {
                    continue;
                } else if ( (f.rgba[3] >= 1.f) && (covered == allSamples) ) {
                    opaque[pixel] = f.distance;
                }
                f.next = heads[pixel];
                heads[pixel] = (int)fragments.size();
                fragments.push_back(f);
                if (wantPoints) {
                    points.push_back(fp);
                }
            }
        }
    }
    // Each pixel: its fragments from the nearest to the farthest, one over the other
    std::vector<const Fragment*> chain;
    for (std::size_t pixel = 0; pixel < nPixels; ++pixel) {
        if (heads[pixel] < 0) {
            continue;
        }
        chain.clear();
        for (int i = heads[pixel]; i >= 0; i = fragments[i].next) {
            chain.push_back(&fragments[i]);
        }
        // the chain is from the last added to the first: put it back in the order of the scene, so that of two
        // surfaces at the same distance the first one of the scene is in front
        std::reverse( chain.begin(), chain.end() );
        if (chain.size() > 1) {
            std::stable_sort(chain.begin(), chain.end(), [](const Fragment* l, const Fragment* r) {
                    return l->distance < r->distance;
                });
        }
        float* dst = rgba + pixel * 4;
        bool whole = true;
        if (partly) {
            for (std::size_t i = 0; i < chain.size() && whole; ++i) {
                whole = (chain[i]->samples == allSamples);
            }
        }
        if (whole) {
            float left = 1.f; // what the fragments in front let through
            for (std::size_t i = 0; i < chain.size() && left > 0.f; ++i) {
                const Fragment& f = *chain[i];
                for (int k = 0; k < 4; ++k) {
                    dst[k] += f.rgba[k] * left;
                }
                left *= std::max(0.f, 1.f - f.rgba[3]);
            }
        } else {
            // each sample has its own pile of surfaces; the pixel is their mean
            double sums[4] = { 0., 0., 0., 0. };
            for (int s = 0; s < nSamples; ++s) {
                float left = 1.f;
                for (std::size_t i = 0; i < chain.size() && left > 0.f; ++i) {
                    const Fragment& f = *chain[i];
                    if ( !( f.samples & (1u << s) ) ) {
                        continue;
                    }
                    for (int k = 0; k < 4; ++k) {
                        sums[k] += f.rgba[k] * left;
                    }
                    left *= std::max(0.f, 1.f - f.rgba[3]);
                }
            }
            for (int k = 0; k < 4; ++k) {
                dst[k] = (float)(sums[k] / nSamples);
            }
        }
        if (depth) {
            // the nearest surface; one whose alpha is under 0.0001 is not there for the depth (Nuke's threshold:
            // a depth at an alpha of 0.000102, none at 0.000093)
            float d = std::numeric_limits<float>::infinity();
            for (std::size_t i = 0; i < chain.size(); ++i) {
                if (chain[i]->rgba[3] >= 1e-4f) {
                    d = std::min(d, chain[i]->nearest);
                }
            }
            depth[pixel] = ( (d > 0.f) && (d < std::numeric_limits<float>::infinity()) ) ? 1.f / d : 0.f;
        }
        if (wantPoints) {
            // the surface in front (the chain is from the nearest), with the same threshold as the depth
            for (std::size_t i = 0; i < chain.size(); ++i) {
                if (chain[i]->rgba[3] < 1e-4f) {
                    continue;
                }
                const FragmentPoint& fp = points[chain[i] - &fragments[0]];
                if (outputs.position) {
                    std::copy(fp.position, fp.position + 3, outputs.position + pixel * 3);
                }
                if (outputs.normal) {
                    std::copy(fp.normal, fp.normal + 3, outputs.normal + pixel * 3);
                }
                if (outputs.motion) {
                    std::copy(fp.motion, fp.motion + 2, outputs.motion + pixel * 2);
                }
                break;
            }
        }
    }

    return true;
} // PreparedScene::render
} // namespace Geo3D

NATRON_NAMESPACE_EXIT
