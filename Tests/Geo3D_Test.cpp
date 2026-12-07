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

// The 3D system without nodes (Engine/Geo3D.h): the matrix of the transform parameters, the camera, the
// primitives, the texture filter and the renderer. The numbers that are not derived here were measured in the
// application whose scripts are imported: they are what the pictures must match.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cmath>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/Geo3D.h"
#include "Engine/RectI.h"

NATRON_NAMESPACE_USING
using namespace Geo3D;

namespace {
const RectI kFormat(0, 0, 640, 360);

void
expectMatrix(const Mat4& m,
             const double expected[16],
             const char* what)
{
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            EXPECT_NEAR(expected[r * 4 + c], m.m[r][c], 2e-6) << what << ": row " << r << ", column " << c;
        }
    }
}

TransformParams
fullParams()
{
    TransformParams p;
    const double t[3] = {0.3, -0.2, 1.5}, r[3] = {25., 40., 10.}, s[3] = {1.5, 0.5, 2.}, k[3] = {20., 30., 40.}, pv[3] = {0.5, 0.28, -0.4};

    for (int i = 0; i < 3; ++i) {
        p.translate[i] = t[i];
        p.rotate[i] = r[i];
        p.scale[i] = s[i];
        p.skew[i] = k[i];
        p.pivot[i] = pv[i];
    }

    return p;
}

Camera
cameraAt(double z)
{
    Camera camera;

    camera.world = Mat4::translation(0., 0., z);

    return camera;
}

/// A card of width 1 with the proportions of the format, of one colour
Scene
cardScene(float r,
          float g,
          float b,
          float a,
          const Mat4& world = Mat4(),
          int rows = 8,
          int columns = 8)
{
    Scene scene;
    Object object;

    object.mesh = Mesh::makeCard(1., 360. / 640., rows, columns, 0);
    object.world = world;
    object.material = std::make_shared<ConstantMaterial>(r, g, b, a);
    scene.objects.push_back(object);

    return scene;
}

struct Picture
{
    RectI roi;
    std::vector<float> rgba, depth;

    const float* at(int x,
                    int y) const
    {
        return &rgba[( (std::size_t)(y - roi.y1) * roi.width() + (x - roi.x1) ) * 4];
    }

    float depthAt(int x,
                  int y) const
    {
        return depth[(std::size_t)(y - roi.y1) * roi.width() + (x - roi.x1)];
    }
};

Picture
render(const Scene& scene,
       const Camera& camera,
       const RectI& roi = kFormat,
       const RenderSettings& settings = RenderSettings() )
{
    Picture picture;

    picture.roi = roi;
    picture.rgba.assign( (std::size_t)roi.width() * roi.height() * 4, -1.f );
    picture.depth.assign( (std::size_t)roi.width() * roi.height(), -1.f );
    const PreparedScene prepared(scene, camera, kFormat);
    EXPECT_TRUE( prepared.render(roi, settings, &picture.rgba[0], &picture.depth[0], NULL, NULL) );

    return picture;
}

/// A texture of the size of the format whose pixel (x, y) is given by a function
template <typename F>
TextureConstPtr
makeTexture(int width,
            int height,
            const F& value)
{
    std::shared_ptr<std::vector<float> > pixels = std::make_shared<std::vector<float> >( (std::size_t)width * height * 4 );

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            float* p = &(*pixels)[( (std::size_t)y * width + x ) * 4];
            p[0] = p[1] = p[2] = (float)value(x, y);
            p[3] = 1.f;
        }
    }
    std::shared_ptr<Geo3D::Texture> texture = std::make_shared<Geo3D::Texture>();
    texture->keepAlive = pixels;
    texture->pixels = &(*pixels)[0];
    texture->nComps = 4;
    texture->bounds = texture->format = RectI(0, 0, width, height);

    return texture;
}

double
xOnly(int x,
      int /*y*/)
{
    return x;
}
} // namespace

TEST(Geo3DTransform, DefaultIsTheIdentity)
{
    EXPECT_TRUE( makeTransform( TransformParams() ).isIdentity() );
}

TEST(Geo3DTransform, RotationOrders)
{
    TransformParams p;

    p.rotate[0] = 25.;
    p.rotate[1] = 40.;
    p.rotate[2] = 10.;
    {
        // the default: about Z, then X, then Y
        const double expected[16] = {0.801578701, 0.134504527, 0.582563341, 0, 0.157378688, 0.892538905, -0.42261827, 0,
                                     -0.576804578, 0.430444837, 0.694272041, 0, 0, 0, 0, 1};
        expectMatrix(makeTransform(p), expected, "ZXY");
    }
    {
        const double expected[16] = {0.754406512, 0.110148057, 0.647099853, 0, 0.133022219, 0.939711094, -0.315036684, 0,
                                     -0.642787576, 0.323744386, 0.694272041, 0, 0, 0, 0, 1};
        p.rotationOrder = eRotationOrderXYZ;
        expectMatrix(makeTransform(p), expected, "XYZ");
    }
    {
        const double expected[16] = {0.754406512, -0.173648179, 0.633022189, 0, 0.392212838, 0.892538905, -0.222583324, 0,
                                     -0.52634573, 0.416197747, 0.74144423, 0, 0, 0, 0, 1};
        p.rotationOrder = eRotationOrderYZX;
        expectMatrix(makeTransform(p), expected, "YZX");
    }
}

TEST(Geo3DTransform, SkewIsThreeAnglesDoneWithTheRotation)
{
    TransformParams p;

    p.skew[0] = 20.;
    Mat4 m = makeTransform(p);
    EXPECT_NEAR(std::tan(20. * 3.14159265358979323846 / 180.), m.m[0][1], 1e-12); // x along y
    p.skew[0] = 0.;
    p.skew[1] = 20.;
    m = makeTransform(p);
    EXPECT_NEAR(0.363970234, m.m[1][0], 1e-8); // y along x
    p.skew[1] = 0.;
    p.skew[2] = 20.;
    m = makeTransform(p);
    EXPECT_NEAR(0.363970234, m.m[1][2], 1e-8); // y along z
}

TEST(Geo3DTransform, EveryOrderWithSkewAndPivot)
{
    const TransformOrderEnum orders[6] = {eTransformOrderSRT, eTransformOrderSTR, eTransformOrderRST, eTransformOrderRTS, eTransformOrderTSR, eTransformOrderTRS};
    const char* const names[6] = {"SRT", "STR", "RST", "RTS", "TSR", "TRS"};
    const double expected[6][16] = {
        {1.31885242, 0.213127658, 1.39085209, 0.63723892, 1.00902939, 0.474910021, 0.652621508, -0.296440899,
         -0.492430687, 0.110252567, 2.11091614, 2.15971112, 0, 0, 0, 1},
        {1.31885242, 0.213127658, 1.39085209, 1.55889738, 1.00902939, 0.474910021, 0.652621508, 0.404867053,
         -0.492430687, 0.110252567, 2.11091614, 2.10031104, 0, 0, 0, 1},
        {1.31885231, 0.639382958, 1.04313898, 0.37880221, 0.33634311, 0.474910021, 0.163155377, -0.155884206,
         -0.656574249, 0.441010267, 2.11091614, 2.14917088, 0, 0, 0, 1},
        {1.31885231, 0.639382958, 1.04313898, 0.528802276, 0.33634311, 0.474910021, 0.163155377, -0.0558841974,
         -0.656574249, 0.441010267, 2.11091614, 3.64917064, 0, 0, 0, 1},
        {1.31885242, 0.213127658, 1.39085209, 2.77654743, 1.00902939, 0.474910021, 0.652621508, 1.09021819,
         -0.492430687, 0.110252567, 2.11091614, 3.65630531, 0, 0, 0, 1},
        {1.31885231, 0.639382958, 1.04313898, 1.91128981, 0.33634311, 0.474910021, 0.163155377, 0.294769764,
         -0.656574249, 0.441010267, 2.11091614, 3.53037047, 0, 0, 0, 1}
    };

    for (int i = 0; i < 6; ++i) {
        TransformParams p = fullParams();
        p.order = orders[i];
        expectMatrix(makeTransform(p), expected[i], names[i]);
    }
}

TEST(Geo3DTransform, UniformScaleAndPivotRotation)
{
    {
        TransformParams p = fullParams();
        p.uniformScale = 1.6;
        const double expected[16] = {2.11016393, 0.341004252, 2.22536349, 0.539582312, 1.614447, 0.759856045, 1.04419446, -0.522305429,
                                     -0.787889123, 0.176404104, 3.37746596, 2.79553795, 0, 0, 0, 1};
        expectMatrix(makeTransform(p), expected, "uniform scale");
    }
    {
        TransformParams p = fullParams();
        p.pivotRotate[0] = 15.;
        p.pivotRotate[1] = 25.;
        p.pivotRotate[2] = 35.;
        const double expected[16] = {1.0510627, 0.172703996, 1.41348171, 1.53137946, 1.54043365, 1.27107716, 0.634134531, -0.574111342,
                                     0.0695260763, -0.258882016, 1.58253956, 1.41017938, 0, 0, 0, 1};
        expectMatrix(makeTransform(p), expected, "pivot rotation");
    }
    {
        // alone, the rotation of the pivot does nothing
        TransformParams p;
        p.pivot[0] = 0.5;
        p.pivotRotate[1] = 25.;
        const double expected[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        expectMatrix(makeTransform(p), expected, "pivot alone");
    }
}

TEST(Geo3DTransform, Inverse)
{
    const Mat4 m = makeTransform( fullParams() );
    Mat4 inverse;

    ASSERT_TRUE( m.inverse(&inverse) );
    const double identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    expectMatrix(m * inverse, identity, "m * inverse");
    EXPECT_FALSE( Mat4::scaling(1., 0., 1.).inverse(&inverse) );
    EXPECT_TRUE( inverse.isIdentity() );
}

TEST(Geo3DTransform, LookAt)
{
    const Vec3 position(1.5, 0.8, 2.5), target(0.3, 0.1, 0.);
    // a rotation and three sizes: the rotation is replaced, the place and the sizes are kept
    const Mat4 world = Mat4::translation(position.x, position.y, position.z) * Mat4::rotation(2, 30.) * Mat4::scaling(2., 3., 4.);
    const Vec3 to = target - position;
    const double length = std::sqrt( dot(to, to) );
    const LookAxisEnum axes[6] = {eLookAxisMinusZ, eLookAxisPlusZ, eLookAxisMinusY, eLookAxisPlusY, eLookAxisMinusX, eLookAxisPlusX};
    const Vec3 directions[6] = { Vec3(0., 0., -1.), Vec3(0., 0., 1.), Vec3(0., -1., 0.), Vec3(0., 1., 0.), Vec3(-1., 0., 0.), Vec3(1., 0., 0.) };
    const double sizes[6] = {4., 4., 3., 3., 2., 2.};

    for (int i = 0; i < 6; ++i) {
        const Mat4 m = lookAt(world, target, axes[i]);
        const Vec3 d = m.transformVector(directions[i]);
        EXPECT_NEAR(to.x / length * sizes[i], d.x, 1e-9) << i;
        EXPECT_NEAR(to.y / length * sizes[i], d.y, 1e-9) << i;
        EXPECT_NEAR(to.z / length * sizes[i], d.z, 1e-9) << i;
        EXPECT_DOUBLE_EQ(position.x, m.m[0][3]);
        EXPECT_DOUBLE_EQ(position.y, m.m[1][3]);
        EXPECT_DOUBLE_EQ(position.z, m.m[2][3]);
    }
    // no roll: the X axis of a camera that looks at something stays level
    const Mat4 camera = lookAt(world, target, eLookAxisMinusZ);
    EXPECT_NEAR(0., camera.m[1][0], 1e-12);
    EXPECT_GT(camera.m[1][1], 0.); // and its Y axis points up
    // nothing to look at
    const Mat4 same = lookAt(world, position, eLookAxisMinusZ);
    EXPECT_DOUBLE_EQ(world.m[0][0], same.m[0][0]);
    EXPECT_DOUBLE_EQ(world.m[1][0], same.m[1][0]);
}

TEST(Geo3DCamera, TheHorizontalApertureIsTheWidthOfThePicture)
{
    Camera camera; // focal 50, horizontal aperture 24.576
    double x, y, distance;

    // the edge of a card of width 1, 3 away: the card is 640 * (50 / 24.576) / 3 pixels wide
    ASSERT_TRUE( projectPoint(camera, kFormat, Vec3(0.5, 0.28125, -3.), &x, &y, &distance) );
    EXPECT_NEAR(320. + 640. * (50. / 24.576) / 3. / 2., x, 1e-9);
    EXPECT_NEAR(180. + 360. * (50. / 24.576) / 3. / 2., y, 1e-9);
    EXPECT_DOUBLE_EQ(3., distance);
    EXPECT_FALSE( projectPoint(camera, kFormat, Vec3(0.5, 0., 1.), &x, &y, &distance) ); // behind the camera
    camera.projection = eProjectionOrthographic;
    ASSERT_TRUE( projectPoint(camera, kFormat, Vec3(0.5, 0., -3.), &x, &y, &distance) );
    EXPECT_NEAR(320. + 640. * (50. / 24.576) / 2., x, 1e-9); // whatever the distance
}

TEST(Geo3DMesh, Card)
{
    const std::shared_ptr<Mesh> card = Mesh::makeCard(1., 0.75, 2, 3, 0);

    ASSERT_EQ( 12u, card->positions.size() );
    EXPECT_EQ( 2u * 3u * 2u * 3u, card->triangles.size() );
    EXPECT_DOUBLE_EQ(-0.5, card->positions[0].x);
    EXPECT_DOUBLE_EQ(-0.375, card->positions[0].y);
    EXPECT_DOUBLE_EQ(0.5, card->positions[11].x);
    EXPECT_DOUBLE_EQ(0.375, card->positions[11].y);
    EXPECT_DOUBLE_EQ(1., card->uvs[2 * 11]);
    EXPECT_DOUBLE_EQ(1., card->uvs[2 * 11 + 1]);
    // the other planes: the image runs along +Z (YZ) and +X (ZX), its top is +Y (YZ) and +Z (ZX)
    const std::shared_ptr<Mesh> yz = Mesh::makeCard(1., 0.75, 1, 1, 1);
    EXPECT_DOUBLE_EQ(-0.5, yz->positions[0].z);
    EXPECT_DOUBLE_EQ(0.5, yz->positions[1].z);
    EXPECT_DOUBLE_EQ(0.375, yz->positions[2].y);
    const std::shared_ptr<Mesh> zx = Mesh::makeCard(1., 0.75, 1, 1, 2);
    EXPECT_DOUBLE_EQ(0.5, zx->positions[1].x);
    EXPECT_DOUBLE_EQ(-0.375, zx->positions[0].z);
    EXPECT_DOUBLE_EQ(0.375, zx->positions[2].z);
}

TEST(Geo3DMesh, SphereIsWholeAndTheExtentsPlaceTheImage)
{
    const std::shared_ptr<Mesh> sphere = Mesh::makeSphere(2.5, 4, 6, 360., 180.);

    for (std::size_t i = 0; i < sphere->positions.size(); ++i) {
        const Vec3& p = sphere->positions[i];
        EXPECT_NEAR(2.5, std::sqrt( dot(p, p) ), 1e-12);
    }
    // the first column is at the front (+Z); the second row of the grid is at -45 degrees
    const Vec3& first = sphere->positions[7];
    EXPECT_NEAR(0., first.x, 1e-12);
    EXPECT_NEAR(2.5 * std::sqrt(0.5), first.z, 1e-12);
    EXPECT_NEAR(-2.5 * std::sqrt(0.5), first.y, 1e-12);
    // the columns go towards +X
    EXPECT_GT(sphere->positions[8].x, 0.);
    // an image over half the turn and half the height: the same sphere, the image about its middle
    const std::shared_ptr<Mesh> half = Mesh::makeSphere(2.5, 4, 6, 180., 90.);
    ASSERT_EQ( sphere->positions.size(), half->positions.size() );
    EXPECT_DOUBLE_EQ(sphere->positions[9].x, half->positions[9].x);
    EXPECT_DOUBLE_EQ(-0.5, half->uvs[0]);     // u = 0 of the whole turn
    EXPECT_DOUBLE_EQ(0.5, half->uvs[2 * 3]);  // the back
    EXPECT_DOUBLE_EQ(1.5, half->uvs[2 * 6]);  // u = 1
    EXPECT_DOUBLE_EQ(-0.5, half->uvs[1]);     // the bottom
}

TEST(Geo3DMesh, CubeAndCylinder)
{
    const std::shared_ptr<Mesh> cube = Mesh::makeCube(Vec3(-1., -2., -3.), Vec3(4., 5., 6.), 1, 1);

    ASSERT_EQ( 24u, cube->positions.size() );
    EXPECT_EQ( 36u, cube->triangles.size() );
    // the front face, then the back face seen from behind
    EXPECT_DOUBLE_EQ(-1., cube->positions[0].x);
    EXPECT_DOUBLE_EQ(6., cube->positions[0].z);
    EXPECT_DOUBLE_EQ(4., cube->positions[4].x);
    EXPECT_DOUBLE_EQ(-3., cube->positions[4].z);
    const std::shared_ptr<Mesh> cylinder = Mesh::makeCylinder(2., 3., 1, 6, 360., false, false);
    ASSERT_EQ( 14u, cylinder->positions.size() );
    EXPECT_NEAR(0., cylinder->positions[0].x, 1e-12);
    EXPECT_NEAR(2., cylinder->positions[0].z, 1e-12);
    EXPECT_DOUBLE_EQ(-1.5, cylinder->positions[0].y);
    EXPECT_DOUBLE_EQ(1.5, cylinder->positions[7].y);
    EXPECT_GT( Mesh::makeCylinder(2., 3., 1, 6, 360., true, true)->triangles.size(), cylinder->triangles.size() );
}

TEST(Geo3DTexture, APixelCentreGivesThePixel)
{
    const TextureConstPtr texture = makeTexture(8, 4, xOnly);
    const FilterEnum filters[9] = {eFilterImpulse, eFilterBilinear, eFilterCubic, eFilterKeys, eFilterSimon, eFilterRifman,
                                   eFilterMitchell, eFilterParzen, eFilterNotch};
    float rgba[4];

    for (int f = 0; f < 6; ++f) { // the filters that go through the pixels
        texture->sample(3.5 / 8., 1.5 / 4., NULL, filters[f], rgba);
        EXPECT_NEAR(3., rgba[0], 1e-6) << "filter " << f;
        EXPECT_NEAR(1., rgba[3], 1e-6) << "filter " << f;
    }
    for (int f = 0; f < 9; ++f) { // all of them keep a ramp: their weights sum to 1 and are symmetrical
        texture->sample(4. / 8., 2. / 4., NULL, filters[f], rgba);
        if (f != 0) {
            EXPECT_NEAR(3.5, rgba[0], 1e-6) << "filter " << f;
        }
        EXPECT_NEAR(1., rgba[3], 1e-6) << "filter " << f;
    }
}

TEST(Geo3DTexture, ThePixelsOfTheEdgeAreRepeated)
{
    const TextureConstPtr texture = makeTexture(8, 4, xOnly);
    float rgba[4];

    texture->sample(-0.3, 0.5, NULL, eFilterCubic, rgba);
    EXPECT_FLOAT_EQ(0.f, rgba[0]);
    EXPECT_FLOAT_EQ(1.f, rgba[3]);
    texture->sample(1.7, -2., NULL, eFilterCubic, rgba);
    EXPECT_FLOAT_EQ(7.f, rgba[0]);
    EXPECT_FLOAT_EQ(1.f, rgba[3]);
    // inside the format, what is outside the bounds of the image is transparent
    std::shared_ptr<Geo3D::Texture> cropped = std::make_shared<Geo3D::Texture>(*texture);
    cropped->format = RectI(0, 0, 16, 4);
    cropped->sample(12.5 / 16., 0.5, NULL, eFilterCubic, rgba);
    EXPECT_FLOAT_EQ(0.f, rgba[3]);
}

TEST(Geo3DTexture, BlackOutside)
{
    const TextureConstPtr repeated = makeTexture( 8, 4, [](int, int) {
            return 1.;
        } );
    std::shared_ptr<Geo3D::Texture> black = std::make_shared<Geo3D::Texture>(*repeated);
    float rgba[4];

    black->blackOutside = true;
    // inside, the same
    black->sample(3.5 / 8., 0.5, NULL, eFilterCubic, rgba);
    EXPECT_FLOAT_EQ(1.f, rgba[0]);
    // on the edge, half of the filter is on the image
    black->sample(0., 0.5, NULL, eFilterCubic, rgba);
    EXPECT_NEAR(0.5, rgba[0], 1e-6);
    EXPECT_NEAR(0.5, rgba[3], 1e-6);
    repeated->sample(0., 0.5, NULL, eFilterCubic, rgba);
    EXPECT_FLOAT_EQ(1.f, rgba[3]);
    // past the reach of the filter, nothing
    black->sample(-1.01 / 8., 0.5, NULL, eFilterCubic, rgba);
    EXPECT_FLOAT_EQ(0.f, rgba[3]);
    black->sample(0.5, 1.5, NULL, eFilterImpulse, rgba);
    EXPECT_FLOAT_EQ(0.f, rgba[3]);
    black->sample(0.5, 0.9, NULL, eFilterImpulse, rgba);
    EXPECT_FLOAT_EQ(1.f, rgba[3]);
}

TEST(Geo3DTexture, ThePositionIsReadInSixtyFourthsOfAPixel)
{
    const TextureConstPtr texture = makeTexture(8, 4, xOnly);
    float a[4], b[4], c[4];

    // within the same 64th: the same value; half a 64th further: the next one
    texture->sample( (3.5 + 0.1 / 64.) / 8., 0.5, NULL, eFilterCubic, a );
    texture->sample( (3.5 + 0.4 / 64.) / 8., 0.5, NULL, eFilterCubic, b );
    texture->sample( (3.5 + 0.6 / 64.) / 8., 0.5, NULL, eFilterCubic, c );
    EXPECT_FLOAT_EQ(3.f, a[0]);
    EXPECT_FLOAT_EQ(a[0], b[0]);
    EXPECT_GT(c[0], b[0]);
}

TEST(Geo3DTexture, AlongTheRowsOfThePicture)
{
    // One white pixel, in a picture turned by 30 degrees about the centre of that pixel, and drawn scale times
    // larger: the value of the pixel of the picture that is (a, b) pixels from it
    const int size = 16, at = 8;
    const TextureConstPtr texture = makeTexture( size, size, [](int x, int y) {
            return (x == 8 && y == 8) ? 1. : 0.;
        } );
    const double c = std::cos(M_PI / 6.), s = std::sin(M_PI / 6.);
    const auto value = [&](int a, int b, double scale, const TextureFilter& filter) {
                           const double duv[4] = {c / scale / size, s / scale / size, -s / scale / size, c / scale / size};
                           float rgba[4];

                           texture->sample( (at + 0.5) / size + a * duv[0] + b * duv[1], (at + 0.5) / size + a * duv[2] + b * duv[3],
                                            duv, filter, rgba );

                           return rgba[0];
                       };
    const TextureFilter cubic(eFilterCubic, true), keys(eFilterKeys, true);

    // The values are those of a 2D transform of the application whose pictures these must match.
    // The neighbours in the row get a little of the pixel; those above and below, nothing: not what the
    // rectangle that a pixel covers gives
    EXPECT_NEAR(1., value(0, 0, 1., cubic), 1e-6);
    EXPECT_NEAR(0.05376, value(1, 0, 1., cubic), 1e-5);
    EXPECT_NEAR(0.05376, value(-1, 0, 1., cubic), 1e-5);
    EXPECT_NEAR(0., value(0, 1, 1., cubic), 1e-6);
    EXPECT_NEAR(0., value(0, -1, 1., cubic), 1e-6);
    EXPECT_GT(value(0, 1, 1., eFilterCubic), 0.01);
    // a filter with negative lobes
    EXPECT_NEAR(0.10569, value(1, 0, 1., keys), 1e-5);
    EXPECT_NEAR(-0.03129, value(0, 1, 1., keys), 1e-5);
    EXPECT_NEAR(-0.04153, value(-1, 1, 1., keys), 1e-5);
    EXPECT_NEAR(0.00410, value(1, 1, 1., keys), 1e-5);
    EXPECT_NEAR(-0.02591, value(2, 0, 1., keys), 1e-5);
    // larger
    EXPECT_NEAR(0.38377, value(1, 0, 1.5, cubic), 1e-5);
    EXPECT_NEAR(0.10396, value(0, 1, 1.5, cubic), 1e-5);
    EXPECT_NEAR(0.11732, value(-1, 1, 1.5, cubic), 1e-5);
    EXPECT_NEAR(0.00344, value(1, 1, 1.5, cubic), 1e-5);
    // smaller: the filters are wider
    EXPECT_NEAR(0.32008, value(0, 0, 0.5, cubic), 1e-5);
    EXPECT_NEAR(0.07894, value(0, 0, 0.25, cubic), 1e-5);
    EXPECT_NEAR(0.00023, value(1, 0, 0.25, cubic), 1e-5);
}

TEST(Geo3DTexture, ASmallerPictureTakesInAllThePixelsItCovers)
{
    // stripes one pixel wide: drawn 4 times smaller, their mean, whatever the place
    const TextureConstPtr texture = makeTexture( 64, 4, [](int x, int) {
            return (double)(x % 2);
        } );
    const double duv[4] = {4. / 64., 0., 0., 1. / 4.};
    float rgba[4];

    for (int i = 0; i < 5; ++i) {
        texture->sample( (20. + i * 0.37) / 64., 0.5, duv, eFilterCubic, rgba );
        EXPECT_NEAR(0.5, rgba[0], 0.02) << i;
    }
    // at its own size, the stripes are there
    texture->sample(20.5 / 64., 0.5, NULL, eFilterCubic, rgba);
    EXPECT_FLOAT_EQ(0.f, rgba[0]);
    // the width of the filter goes through the table by a whole number of entries: 64 / 1.47456 is 43 entries
    // from a pixel to the next. Stripes 3 pixels wide, sampled on the edge of a stripe.
    const TextureConstPtr wide = makeTexture( 64, 4, [](int x, int) {
            return (double)( (x / 3) % 2 );
        } );
    const double minified[4] = {1.47456 / 64., 0., 0., 1. / 4.};
    wide->sample(30.263 / 64., 0.5, minified, eFilterCubic, rgba);
    double sum = 0., weights = 0.;
    for (int i = 28; i <= 32; ++i) {
        const double t = std::fabs(std::floor( (i + 0.5 - 30.263) * 43. + 0.5 ) / 64.);
        const double w = (t < 1.) ? 1. - 3. * t * t + 2. * t * t * t : 0.;
        sum += w * ( (i / 3) % 2 );
        weights += w;
    }
    EXPECT_NEAR(sum / weights, rgba[0], 1e-6);
}

TEST(Geo3DRender, ACardCoversThePixelsWhoseCentreIsInIt)
{
    const Picture picture = render( cardScene(0.2f, 0.4f, 0.6f, 1.f), cameraAt(3.) );
    // 434.03 x 244.14 pixels about the centre: x from 102.99 to 537.01, y from 57.93 to 302.07
    int count = 0;

    for (int y = 0; y < 360; ++y) {
        for (int x = 0; x < 640; ++x) {
            const bool inside = (x >= 103) && (x <= 536) && (y >= 58) && (y <= 301);
            const float* p = picture.at(x, y);
            ASSERT_EQ(inside ? 1.f : 0.f, p[3]) << x << "," << y;
            ASSERT_EQ(inside ? 0.4f : 0.f, p[1]) << x << "," << y;
            ASSERT_NEAR( inside ? 1. / 3. : 0., picture.depthAt(x, y), 1e-6 ) << x << "," << y;
            count += inside;
        }
    }
    EXPECT_EQ(434 * 244, count);
    const PreparedScene prepared(cardScene(1.f, 1.f, 1.f, 1.f), cameraAt(3.), kFormat);
    EXPECT_EQ( RectI(103, 58, 537, 302), prepared.getBounds() );
}

TEST(Geo3DRender, FacesThatShareAnEdgeNeitherLeaveAHoleNorOverlap)
{
    // A half transparent card: a pixel drawn by two faces would be 0.75, a hole 0. With these lenses, edges
    // between faces go exactly through pixel centres, along rows, columns and diagonals.
    const double apertures[3] = {36., 24.576, 30.};

    for (int i = 0; i < 3; ++i) {
        Camera camera = cameraAt(3.);
        camera.hAperture = apertures[i];
        for (int turned = 0; turned < 2; ++turned) {
            const Mat4 world = turned ? Mat4::rotation(2, 45.) * Mat4::scaling(1., 640. / 360., 1.) : Mat4();
            const Scene scene = cardScene(0.5f, 0.5f, 0.5f, 0.5f, world);
            const PreparedScene prepared(scene, camera, kFormat);
            const Picture picture = render(scene, camera);
            const RectI bounds = prepared.getBounds();
            int covered = 0;
            for (int y = 0; y < 360; ++y) {
                for (int x = 0; x < 640; ++x) {
                    const float a = picture.at(x, y)[3];
                    ASSERT_TRUE( (a == 0.f) || (a == 0.5f) ) << "aperture " << apertures[i] << ", " << x << "," << y << ": " << a;
                    covered += (a == 0.5f);
                }
            }
            if (!turned) {
                // a rectangle: all the pixels of its bounds
                EXPECT_EQ(bounds.width() * bounds.height(), covered) << "aperture " << apertures[i];
            } else {
                // a square on its corner: no hole on the row and the column of its centre
                for (int x = bounds.x1 + 2; x < bounds.x2 - 2; ++x) {
                    ASSERT_EQ(0.5f, picture.at(x, 180)[3]) << x;
                    ASSERT_EQ(0.5f, picture.at(x, 179)[3]) << x;
                }
                for (int y = std::max(0, bounds.y1 + 2); y < std::min(360, bounds.y2 - 2); ++y) {
                    ASSERT_EQ(0.5f, picture.at(320, y)[3]) << y;
                    ASSERT_EQ(0.5f, picture.at(319, y)[3]) << y;
                }
            }
        }
    }
}

TEST(Geo3DRender, TheNearestIsInFrontWhateverTheOrderOfTheScene)
{
    for (int order = 0; order < 2; ++order) {
        Scene scene;
        const Scene farCard = cardScene( 1.f, 0.f, 0.f, 1.f, Mat4::translation(0., 0., -1.) );
        const Scene nearCard = cardScene(0.f, 0.25f, 0.f, 0.5f);
        scene.append(order ? farCard : nearCard);
        scene.append(order ? nearCard : farCard);
        const Picture picture = render( scene, cameraAt(3.) );
        const float* centre = picture.at(320, 180);
        EXPECT_FLOAT_EQ(0.5f, centre[0]);  // the far card through the near one
        EXPECT_FLOAT_EQ(0.25f, centre[1]);
        EXPECT_FLOAT_EQ(1.f, centre[3]);
        EXPECT_NEAR(1. / 3., picture.depthAt(320, 180), 1e-6);
        // around the far card (smaller in the picture), the near one alone
        const float* edge = picture.at(110, 180);
        EXPECT_FLOAT_EQ(0.f, edge[0]);
        EXPECT_FLOAT_EQ(0.5f, edge[3]);
        // without transparency every surface is opaque
        RenderSettings settings;
        settings.transparency = false;
        const Picture opaque = render(scene, cameraAt(3.), kFormat, settings);
        EXPECT_FLOAT_EQ(0.f, opaque.at(320, 180)[0]);
        EXPECT_FLOAT_EQ(0.25f, opaque.at(320, 180)[1]);
        EXPECT_FLOAT_EQ(1.f, opaque.at(320, 180)[3]);
    }
}

TEST(Geo3DRender, OnlyTheNearPlaneCuts)
{
    // a card turned so that it goes from 2.57 to 3.43 away
    const Scene scene = cardScene( 1.f, 1.f, 1.f, 1.f, Mat4::rotation(1, 60.) );
    Camera camera = cameraAt(3.);
    const Picture whole = render(scene, camera);

    camera.farPlane = 3.1;
    const Picture farCut = render(scene, camera);
    EXPECT_EQ(whole.rgba, farCut.rgba);
    camera.farPlane = 10000.;
    camera.nearPlane = 2.9;
    const Picture nearCut = render(scene, camera);
    int wholeCount = 0, nearCount = 0;
    for (int x = 0; x < 640; ++x) {
        wholeCount += whole.at(x, 180)[3] > 0.f;
        nearCount += nearCut.at(x, 180)[3] > 0.f;
        if (nearCut.at(x, 180)[3] > 0.f) {
            EXPECT_LE(nearCut.depthAt(x, 180), 1. / 2.9 + 1e-6) << x;
        }
    }
    EXPECT_GT(nearCount, 0);
    EXPECT_LT(nearCount, wholeCount);
    // behind the camera: nothing, and no trouble
    const Picture behind = render( cardScene(1.f, 1.f, 1.f, 1.f), cameraAt(-3.) );
    EXPECT_FLOAT_EQ(0.f, behind.at(320, 180)[3]);
}

TEST(Geo3DRender, ARegionIsThatPartOfThePicture)
{
    Scene scene = cardScene( 0.5f, 0.25f, 0.125f, 0.5f, Mat4::rotation(1, 50.) * Mat4::rotation(2, 20.) );

    scene.append( cardScene( 1.f, 0.f, 0.f, 1.f, Mat4::translation(0.1, 0., -0.5) ) );
    const Camera camera = cameraAt(3.);
    const Picture whole = render(scene, camera);
    const RectI regions[4] = { RectI(0, 0, 300, 170), RectI(300, 0, 640, 170), RectI(0, 170, 331, 360), RectI(331, 170, 640, 360) };
    for (int i = 0; i < 4; ++i) {
        const Picture part = render(scene, camera, regions[i]);
        for (int y = regions[i].y1; y < regions[i].y2; ++y) {
            for (int x = regions[i].x1; x < regions[i].x2; ++x) {
                for (int c = 0; c < 4; ++c) {
                    ASSERT_EQ(whole.at(x, y)[c], part.at(x, y)[c]) << "region " << i << ", " << x << "," << y;
                }
                ASSERT_EQ( whole.depthAt(x, y), part.depthAt(x, y) );
            }
        }
    }
    // outside the format too
    const Picture around = render( scene, camera, RectI(-50, -20, 0, 380) );
    EXPECT_FLOAT_EQ(0.f, around.at(-10, 180)[3]);
}

TEST(Geo3DRender, ATexturedCardFacingTheCameraAtItsOwnSizeIsTheImage)
{
    // a card that fills the picture exactly: the camera sees a width of 1 at the distance focal / aperture
    const TextureConstPtr texture = makeTexture( 640, 360, [](int x, int y) {
            return ( (x / 7 + y / 5) % 2 ) ? 0.75 : 0.125 + x * 0.001;
        } );
    Scene scene;
    Object object;

    object.mesh = Mesh::makeCard(1., 360. / 640., 8, 8, 0);
    object.material = std::make_shared<TextureMaterial>(texture);
    scene.objects.push_back(object);
    const Picture picture = render( scene, cameraAt(50. / 24.576) );
    for (int y = 0; y < 360; y += 7) {
        for (int x = 0; x < 640; x += 3) {
            float expected[4];
            texture->fetch(x, y, expected);
            ASSERT_NEAR(expected[0], picture.at(x, y)[0], 1e-5) << x << "," << y;
            ASSERT_FLOAT_EQ(1.f, picture.at(x, y)[3]) << x << "," << y;
        }
    }
}

TEST(Geo3DMaterial, AProjectionSeenByItsOwnCameraIsTheImage)
{
    const TextureConstPtr texture = makeTexture( 640, 360, [](int x, int y) {
            return ( (x / 9 + y / 11) % 2 ) ? 0.5 : 0.25;
        } );
    const Camera camera = cameraAt(3.);
    Scene scene;
    Object object;

    object.mesh = Mesh::makeSphere(1., 30, 30, 360., 180.);
    object.material = std::make_shared<ProjectionMaterial>(texture, camera, eProjectOnBoth, true);
    scene.objects.push_back(object);
    const Picture picture = render(scene, camera);
    for (int y = 3; y < 360; y += 11) {
        for (int x = 3; x < 640; x += 13) {
            float expected[4];
            texture->fetch(x, y, expected);
            ASSERT_NEAR(expected[0], picture.at(x, y)[0], 1e-5) << x << "," << y;
        }
    }
    // The sphere seen from the other side: the surfaces whose visible side is turned away from the projector
    // receive nothing with "front", and all of it with "back"
    Camera behind;
    behind.world = Mat4::translation(0., 0., -3.) * Mat4::rotation(1, 180.);
    scene.objects[0].material = std::make_shared<ProjectionMaterial>(texture, camera, eProjectOnFront, true);
    EXPECT_FLOAT_EQ(0.f, render(scene, behind).at(320, 180)[3]);
    scene.objects[0].material = std::make_shared<ProjectionMaterial>(texture, camera, eProjectOnBack, true);
    EXPECT_FLOAT_EQ(1.f, render(scene, behind).at(320, 180)[3]);
    EXPECT_FLOAT_EQ(0.f, render(scene, camera).at(320, 180)[3]);
}

TEST(Geo3DMaterial, CropAndMerge)
{
    const TextureConstPtr texture = makeTexture( 640, 360, [](int, int) {
            return 0.5;
        } );
    // the projector sees a width of 1 at the card: a card 3 times as large receives the image in its middle
    const Camera projector = cameraAt(50. / 24.576);
    Scene scene;
    Object object;

    object.mesh = Mesh::makeCard(3., 3. * 360. / 640., 8, 8, 0);
    object.material = std::make_shared<ProjectionMaterial>(texture, projector, eProjectOnBoth, true);
    scene.objects.push_back(object);
    const Camera camera = cameraAt(3. * 50. / 24.576); // sees all of the card
    const Picture cropped = render(scene, camera);
    EXPECT_FLOAT_EQ(0.5f, cropped.at(320, 180)[0]);
    EXPECT_FLOAT_EQ(0.f, cropped.at(100, 180)[3]);
    // without crop the pixels of the edges of the image go on
    scene.objects[0].material = std::make_shared<ProjectionMaterial>(texture, projector, eProjectOnBoth, false);
    EXPECT_FLOAT_EQ(1.f, render(scene, camera).at(100, 180)[3]);
    // A over B
    const MaterialConstPtr a = std::make_shared<ConstantMaterial>(0.25f, 0.f, 0.f, 0.5f);
    const MaterialConstPtr b = std::make_shared<ConstantMaterial>(0.f, 1.f, 0.f, 1.f);
    scene.objects[0].material = std::make_shared<MergedMaterial>(a, b, eMaterialMergeOver);
    const Picture merged = render(scene, camera);
    EXPECT_FLOAT_EQ(0.25f, merged.at(320, 180)[0]);
    EXPECT_FLOAT_EQ(0.5f, merged.at(320, 180)[1]);
    EXPECT_FLOAT_EQ(1.f, merged.at(320, 180)[3]);
}

TEST(Geo3DRender, SameFaces)
{
    const Camera camera = cameraAt(3.);
    const PreparedScene a(cardScene(1.f, 1.f, 1.f, 1.f), camera, kFormat);
    const PreparedScene b(cardScene(0.f, 0.f, 0.f, 1.f), camera, kFormat);
    const PreparedScene moved(cardScene( 1.f, 1.f, 1.f, 1.f, Mat4::translation(1e-6, 0., 0.) ), camera, kFormat);
    const PreparedScene closer(cardScene(1.f, 1.f, 1.f, 1.f), cameraAt(2.999), kFormat);
    const PreparedScene fewer(cardScene(1.f, 1.f, 1.f, 1.f, Mat4(), 4, 4), camera, kFormat);

    EXPECT_TRUE( a.sameFaces(a) );
    EXPECT_TRUE( a.sameFaces(b) ); // the faces, not what is on them
    EXPECT_FALSE( a.sameFaces(moved) );
    EXPECT_FALSE( a.sameFaces(closer) );
    EXPECT_FALSE( a.sameFaces(fewer) );
}

TEST(Geo3DRender, ThePositionTheNormalAndTheMotionOfTheSurfaceInFront)
{
    // A card of width 1 seen from 3 units: 50 / 24.576 * 640 / 3 pixels wide. A half transparent card in front of
    // it, turned by 30 degrees about Y: the vectors are those of the card in front.
    const double pixelsPerUnit = 50. / 24.576 * 640. / 3.;
    const Camera camera = cameraAt(3.);
    const std::size_t n = 640 * 360;
    std::vector<float> rgba(n * 4), position(n * 3), normal(n * 3), motion(n * 2);
    RenderOutputs outputs;

    outputs.position = &position[0];
    outputs.normal = &normal[0];
    outputs.motion = &motion[0];
    {
        const PreparedScene prepared(cardScene(1.f, 1.f, 1.f, 1.f), camera, kFormat);
        // without another time, no motion
        ASSERT_TRUE( prepared.render(kFormat, RenderSettings(), &rgba[0], outputs, NULL, NULL) );
        const std::size_t p = 180 * 640 + 320;
        EXPECT_NEAR(0.5 / pixelsPerUnit, position[p * 3], 1e-6);
        EXPECT_NEAR(0.5 / pixelsPerUnit, position[p * 3 + 1], 1e-6);
        EXPECT_NEAR(0., position[p * 3 + 2], 1e-6);
        EXPECT_FLOAT_EQ(0.f, normal[p * 3]);
        EXPECT_FLOAT_EQ(0.f, normal[p * 3 + 1]);
        EXPECT_FLOAT_EQ(1.f, normal[p * 3 + 2]);
        EXPECT_FLOAT_EQ(0.f, motion[p * 2]);
        // nothing where the card is not
        EXPECT_FLOAT_EQ(0.f, position[0]);
        EXPECT_FLOAT_EQ(0.f, normal[2]);

        // the card moved by 0.1 to the right and 0.05 up: the same vector everywhere on it
        const PreparedScene moved(cardScene( 1.f, 1.f, 1.f, 1.f, Mat4::translation(0.1, 0.05, 0.) ), camera, kFormat);
        outputs.motionTo = &moved;
        ASSERT_TRUE( prepared.render(kFormat, RenderSettings(), &rgba[0], outputs, NULL, NULL) );
        EXPECT_NEAR(0.1 * pixelsPerUnit, motion[p * 2], 1e-4);
        EXPECT_NEAR(0.05 * pixelsPerUnit, motion[p * 2 + 1], 1e-4);
        EXPECT_NEAR(0.1 * pixelsPerUnit, motion[(100 * 640 + 150) * 2], 1e-4);
        EXPECT_FLOAT_EQ(0.f, motion[0]);
        outputs.motionScale = 4.;
        ASSERT_TRUE( prepared.render(kFormat, RenderSettings(), &rgba[0], outputs, NULL, NULL) );
        EXPECT_NEAR(0.4 * pixelsPerUnit, motion[p * 2], 4e-4);
        outputs.motionScale = 1.;

        // the card one unit nearer: the pixel 400 (80.5 pixels right of the centre) goes half as far again;
        // classic divides the new place by the old distance: the same vector for every pixel
        const PreparedScene nearer(cardScene( 1.f, 1.f, 1.f, 1.f, Mat4::translation(0., 0., 1.) ), camera, kFormat);
        outputs.motionTo = &nearer;
        ASSERT_TRUE( prepared.render(kFormat, RenderSettings(), &rgba[0], outputs, NULL, NULL) );
        const std::size_t q = 180 * 640 + 400;
        EXPECT_NEAR(80.5 * 0.5, motion[q * 2], 1e-4);
        EXPECT_NEAR(0.5 * 0.5, motion[q * 2 + 1], 1e-4);
        outputs.motionType = eMotionVectorClassic;
        ASSERT_TRUE( prepared.render(kFormat, RenderSettings(), &rgba[0], outputs, NULL, NULL) );
        EXPECT_NEAR(-319.5 / 3., motion[q * 2], 1e-4);
        EXPECT_NEAR(-319.5 / 3., motion[p * 2], 1e-4);
        EXPECT_NEAR(-179.5 / 3., motion[q * 2 + 1], 1e-4);
        outputs.motionType = eMotionVectorDistance;
        outputs.motionTo = NULL;
    }
    {
        Scene scene = cardScene(1.f, 1.f, 1.f, 1.f);
        scene.append( cardScene( 0.5f, 0.5f, 0.5f, 0.5f, Mat4::translation(0., 0., 1.) * Mat4::rotation(1, 30.) ) );
        const PreparedScene prepared(scene, camera, kFormat);
        ASSERT_TRUE( prepared.render(kFormat, RenderSettings(), &rgba[0], outputs, NULL, NULL) );
        const std::size_t p = 180 * 640 + 320;
        EXPECT_NEAR(0.5, normal[p * 3], 1e-6);
        EXPECT_NEAR(0., normal[p * 3 + 1], 1e-6);
        EXPECT_NEAR(std::sqrt(3.) / 2., normal[p * 3 + 2], 1e-6);
        EXPECT_NEAR(1., position[p * 3 + 2], 1e-2);
        // on the plane of the card in front: x sin 30 + (z - 1) cos 30 = 0
        EXPECT_NEAR(0., position[p * 3] * 0.5 + (position[p * 3 + 2] - 1.) * std::sqrt(3.) / 2., 1e-6);
    }
}

TEST(Geo3DRender, AnAbortedRenderStops)
{
    const Scene scene = cardScene(1.f, 1.f, 1.f, 1.f);
    const PreparedScene prepared(scene, cameraAt(3.), kFormat);
    std::vector<float> rgba(640 * 360 * 4);

    struct Always
    {
        static bool yes(void*)
        {
            return true;
        }
    };

    EXPECT_FALSE( prepared.render(kFormat, RenderSettings(), &rgba[0], NULL, &Always::yes, NULL) );
}
