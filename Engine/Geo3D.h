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

#ifndef Engine_Geo3D_h
#define Engine_Geo3D_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "Engine/RectI.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief The 3D system: the data that goes between the 3D nodes (a scene of textured meshes, a camera) and the
 * renderer that makes an image of a scene seen by a camera.
 *
 * Nothing here knows about nodes, parameters or the image cache: Engine/GeoNodes.h builds these objects from the
 * graph. Units and conventions are those of the usual compositing 3D space: Y up, a camera looks down -Z,
 * angles in degrees, a card of width 1 for an image, focal length and apertures in the same unit.
 **/
namespace Geo3D {
struct Vec3
{
    double x, y, z;

    Vec3()
        : x(0.), y(0.), z(0.)
    {
    }

    Vec3(double x_, double y_, double z_)
        : x(x_), y(y_), z(z_)
    {
    }
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return Vec3(a.x + b.x, a.y + b.y, a.z + b.z); }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return Vec3(a.x - b.x, a.y - b.y, a.z - b.z); }
inline Vec3 operator*(const Vec3& a, double s) { return Vec3(a.x * s, a.y * s, a.z * s); }
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) { return Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }

/// A 4x4 matrix that multiplies column vectors: m[row][col], the translation is in the last column.
struct Mat4
{
    double m[4][4];

    /// The identity
    Mat4();

    static Mat4 translation(double x, double y, double z);
    static Mat4 scaling(double x, double y, double z);

    /// Rotation about an axis (0: X, 1: Y, 2: Z), counter-clockwise seen from the end of the axis, in degrees
    static Mat4 rotation(int axis, double degrees);

    Mat4 operator*(const Mat4& o) const;
    Vec3 transformPoint(const Vec3& p) const;

    /// The direction (no translation)
    Vec3 transformVector(const Vec3& v) const;

    /// False (and the identity) if the matrix cannot be inverted
    bool inverse(Mat4* inv) const;
    bool isIdentity() const;
};

enum TransformOrderEnum
{
    eTransformOrderSRT = 0,
    eTransformOrderSTR,
    eTransformOrderRST,
    eTransformOrderRTS,
    eTransformOrderTSR,
    eTransformOrderTRS
};

enum RotationOrderEnum
{
    eRotationOrderXYZ = 0,
    eRotationOrderXZY,
    eRotationOrderYXZ,
    eRotationOrderYZX,
    eRotationOrderZXY,
    eRotationOrderZYX
};

/// The values of the transform parameters of an axis, a camera or an object
struct TransformParams
{
    TransformOrderEnum order;
    RotationOrderEnum rotationOrder;
    double translate[3];
    double rotate[3]; // degrees
    double scale[3];
    double uniformScale;
    double skew[3];        // degrees
    double pivot[3];
    double pivotRotate[3]; // degrees

    TransformParams();
};

/**
 * @brief The matrix of a transform. The letters of the order are the order in which the operations are applied
 * to a point (SRT: scale, then rotate, then translate), and those of the rotation order likewise (ZXY: about Z,
 * then X, then Y). The skew is part of the rotation, done before it: its three angles shear x along y, y along
 * x and y along z. All this is done about the pivot, along axes turned by the rotation of the pivot (about X,
 * then Y, then Z).
 **/
Mat4 makeTransform(const TransformParams& p);

/// The axis of an object that is turned towards what it looks at
enum LookAxisEnum
{
    eLookAxisMinusZ = 0,
    eLookAxisPlusZ,
    eLookAxisMinusY,
    eLookAxisPlusY,
    eLookAxisMinusX,
    eLookAxisPlusX
};

/**
 * @brief world, turned so that the given axis points to target: the place and the sizes along the three axes are
 * kept, the rotation is replaced (the skew is lost). The Y axis stays upright (no roll), but for the Y axes.
 **/
Mat4 lookAt(const Mat4& world, const Vec3& target, LookAxisEnum axis);

enum ProjectionEnum
{
    eProjectionPerspective = 0,
    eProjectionOrthographic
};

struct Camera
{
    Mat4 world; // the place of the camera in the scene: it looks down its -Z, its Y is up
    ProjectionEnum projection;
    double focal, hAperture, vAperture;
    double nearPlane, farPlane;
    double winTranslate[2];
    double winScale[2];
    double winRoll; // degrees

    Camera();
};

/**
 * @brief Where a camera sees a point, for a picture of the given format (pixels, square).
 * The point is in the space of the camera. Returns false for a perspective camera when the point is not in
 * front of it. *x, *y: pixel coordinates (the centre of the bottom-left pixel of the format is at +0.5);
 * *distance: the distance along the axis of the camera.
 **/
bool projectPoint(const Camera& camera, const RectI& format, const Vec3& pointInCamera, double* x, double* y, double* distance);

enum FilterEnum
{
    eFilterImpulse = 0,
    eFilterBilinear,
    eFilterCubic,
    eFilterKeys,
    eFilterSimon,
    eFilterRifman,
    eFilterMitchell,
    eFilterParzen,
    eFilterNotch
};

/**
 * @brief How a texture is resampled: the filter, and the pixels of the texture that it takes in.
 *
 * By default these are a rectangle around the place that is sampled, as large as what one pixel of the picture
 * covers. With alongRows it is what a 2D transform of the picture does, one row of the picture after the other: a
 * row of the picture is a line across the texture; along the axis of the texture that this line follows most, the
 * filter is centred on the place that is sampled, and in each of the columns (or rows) that it takes in there,
 * the filter of the other axis is centred on the line. A picture that is only turned stays as sharp as it was.
 **/
struct TextureFilter
{
    FilterEnum type;
    bool alongRows;

    TextureFilter(FilterEnum type_ = eFilterCubic,
                  bool alongRows_ = false)
        : type(type_), alongRows(alongRows_)
    {
    }
};

/**
 * @brief An image used as a texture: float pixels of nComps components (1: alpha, 3: RGB, 4: RGBA) over bounds;
 * the pixels outside bounds are transparent black. format is the rectangle that the texture coordinates
 * (0,0)-(1,1) cover. keepAlive owns the pixels.
 **/
struct Texture
{
    std::shared_ptr<const void> keepAlive;
    const float* pixels;
    int nComps;
    RectI bounds;
    RectI format;
    bool blackOutside; // past the edge of the image: transparent black, instead of the pixel of the edge repeated

    Texture()
        : keepAlive(), pixels(NULL), nComps(0), bounds(), format(), blackOutside(false)
    {
    }

    /**
     * @brief The premultiplied RGBA colour at the texture coordinates (u, v). duv: how much u and v change from
     * one pixel of the picture to the next, {du/dx, du/dy, dv/dx, dv/dy} (NULL: they do not): where the texture
     * is drawn smaller than it is, the filter is made as much wider, so that it takes in all the pixels of the
     * texture that one pixel of the picture covers.
     **/
    void sample(double u, double v, const double* duv, const TextureFilter& filter, float rgba[4]) const;

    /**
     * @brief The colour of pixel (x, y). An image without alpha is opaque. Past the edge of the image (the
     * format, or the bounds where they are larger) the pixel of the edge is repeated, so that the image does
     * not fade at the edges of the object; inside the format, what is outside the bounds is transparent black.
     **/
    void fetch(int x, int y, float rgba[4]) const;
};

typedef std::shared_ptr<const Texture> TextureConstPtr;

/// What is known of a point of a surface when its colour is asked
struct SurfacePoint
{
    double u, v;
    double duv[4]; // from one pixel of the picture to the next: du/dx, du/dy, dv/dx, dv/dy
    Vec3 position; // in the scene
    Vec3 dPdx, dPdy; // how much the position changes from one pixel of the picture to the next
    Vec3 normal;   // in the scene, towards the front of the surface, not normalised
    bool facesCamera;
};

/// The colour of a surface
class Material
{
public:

    virtual ~Material() {}

    /// The premultiplied RGBA colour of the surface at a point
    virtual void shade(const SurfacePoint& point, const TextureFilter& filter, float rgba[4]) const = 0;
};

typedef std::shared_ptr<const Material> MaterialConstPtr;

/// One colour everywhere
class ConstantMaterial
    : public Material
{
public:

    ConstantMaterial(float r, float g, float b, float a)
    {
        _rgba[0] = r;
        _rgba[1] = g;
        _rgba[2] = b;
        _rgba[3] = a;
    }

    virtual void shade(const SurfacePoint& /*point*/, const TextureFilter& /*filter*/, float rgba[4]) const OVERRIDE FINAL
    {
        rgba[0] = _rgba[0];
        rgba[1] = _rgba[1];
        rgba[2] = _rgba[2];
        rgba[3] = _rgba[3];
    }

private:

    float _rgba[4];
};

/// The image connected to an object, placed by the texture coordinates of the object
class TextureMaterial
    : public Material
{
public:

    explicit TextureMaterial(const TextureConstPtr& texture)
        : _texture(texture)
    {
    }

    virtual void shade(const SurfacePoint& point, const TextureFilter& filter, float rgba[4]) const OVERRIDE FINAL;

private:

    TextureConstPtr _texture;
};

/// Which surfaces receive a projected image, of those that are seen: those turned towards the projector, away
/// from it, or both
enum ProjectOnEnum
{
    eProjectOnBoth = 0,
    eProjectOnFront,
    eProjectOnBack
};

/// An image projected on the surfaces through a camera, as a slide projector would
class ProjectionMaterial
    : public Material
{
public:

    ProjectionMaterial(const TextureConstPtr& texture, const Camera& camera, ProjectOnEnum projectOn, bool crop);

    virtual void shade(const SurfacePoint& point, const TextureFilter& filter, float rgba[4]) const OVERRIDE FINAL;

private:

    TextureConstPtr _texture;
    Camera _camera;
    Mat4 _worldToCamera;
    Vec3 _cameraPosition;
    ProjectOnEnum _projectOn;
    bool _crop;
};

enum MaterialMergeEnum
{
    eMaterialMergeNone = 0,
    eMaterialMergeReplace,
    eMaterialMergeOver,
    eMaterialMergeStencil,
    eMaterialMergeMask,
    eMaterialMergePlus,
    eMaterialMergeMax,
    eMaterialMergeMin
};

/// Two materials merged at each point: A over B and the like
class MergedMaterial
    : public Material
{
public:

    MergedMaterial(const MaterialConstPtr& a, const MaterialConstPtr& b, MaterialMergeEnum operation)
        : _a(a), _b(b), _operation(operation)
    {
    }

    virtual void shade(const SurfacePoint& point, const TextureFilter& filter, float rgba[4]) const OVERRIDE FINAL;

private:

    MaterialConstPtr _a, _b;
    MaterialMergeEnum _operation;
};

/// Triangles. A vertex has a position, texture coordinates and a normal; two triangles share a vertex only if
/// they share all three.
struct Mesh
{
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<double> uvs; // 2 per vertex
    std::vector<unsigned int> triangles; // 3 vertex indices per triangle, counter-clockwise seen from the front

    /// A rectangle, centred, of the given size, cut in rows x columns quads. plane: 0 XY (the image runs along
    /// +X, its top is +Y: it faces +Z), 1 YZ (along +Z, top +Y: faces -X), 2 ZX (along +X, top +Z: faces -Y).
    static std::shared_ptr<Mesh> makeCard(double width, double height, int rows, int columns, int plane);

    /// A sphere about the origin, its poles on the Y axis. The image wraps around it, its left and right edges
    /// meeting at the front (+Z), its middle at the back. With extents under 360 and 180 degrees the image
    /// covers only that much of the turn and of the height, about its middle: the rest of the sphere repeats
    /// the pixels of the edges of the image.
    static std::shared_ptr<Mesh> makeSphere(double radius, int rows, int columns, double uExtent, double vExtent);

    /// A box between two corners, the texture on each face
    static std::shared_ptr<Mesh> makeCube(const Vec3& lo, const Vec3& hi, int rows, int columns);

    /// A cylinder about the Y axis, the image wrapped around it as around the sphere
    static std::shared_ptr<Mesh> makeCylinder(double radius, double height, int rows, int columns, double uExtent, bool closeTop, bool closeBottom);

    /// The object of a Wavefront .obj file: its faces (v, vt, vn and f lines; a face of more than three corners
    /// is cut in triangles from its first corner), whatever their groups and materials. A corner without a
    /// normal takes the mean of the normals of the faces around its point, one without a texture coordinate is
    /// at 0, 0. Throws std::runtime_error with a message for the user if the file cannot be read or has no face.
    static std::shared_ptr<Mesh> readObj(const std::string& path);
};

typedef std::shared_ptr<const Mesh> MeshConstPtr;

/// A mesh placed in the scene, with its material (none: the object is not drawn)
struct Object
{
    MeshConstPtr mesh;
    Mat4 world;
    MaterialConstPtr material;
};

struct Scene
{
    std::vector<Object> objects;

    void append(const Scene& other);

    /// Moves all the objects
    void transform(const Mat4& m);
};

typedef std::shared_ptr<const Scene> SceneConstPtr;

struct RenderSettings
{
    TextureFilter filter;
    bool transparency; // false: every surface is opaque (alpha 1), whatever the alpha of its image
    // Antialiasing: where each pixel is sampled, nSamples (32 at most) x, y from its lower left corner; a pixel is
    // the mean of its samples. A surface is looked at once in a pixel (its image, its distance): where the first of
    // the samples that it covers is. NULL: the centre of the pixel.
    const double* samples;
    int nSamples;

    RenderSettings()
        : filter(eFilterCubic), transparency(true), samples(NULL), nSamples(1)
    {
    }
};

class PreparedScene;

/// How the move of a surface between two times is written
enum MotionVectorEnum
{
    eMotionVectorDistance = 0, // the move in the picture, in pixels
    eMotionVectorClassic       // the same, but the place at the other time is divided by the distance of the frame
                               // (not by its own): the same vectors for what stays as far from the camera
};

/**
 * @brief What render() gives besides the picture, each optional (NULL: not wanted), all overwritten, rows of
 * roi.width() pixels from the bottom row up as the picture. They describe the nearest surface of each pixel (one
 * whose alpha is under 0.0001 is not there), where it is looked at; 0 where there is none.
 **/
struct RenderOutputs
{
    float* depth;    // 1 float per pixel: 1 / the distance; with antialiasing, of the nearest sample
    float* position; // 3 floats per pixel: the point of the surface, in the scene
    float* normal;   // 3 floats per pixel: the normal of the surface, in the scene, of length 1
    float* motion;   // 2 floats per pixel: where the surface goes in the picture of motionTo, from where it is
                     // (the moves of the corners of its face, spread over the face)
    // The same scene at another time (the same objects in the same order: an object moves with its place in the
    // scene, a change of its shape is not followed). Without it the motion is 0.
    const PreparedScene* motionTo;
    MotionVectorEnum motionType;
    double motionScale; // multiplies the motion

    RenderOutputs()
        : depth(NULL), position(NULL), normal(NULL), motion(NULL), motionTo(NULL), motionType(eMotionVectorDistance), motionScale(1.)
    {
    }
};

/**
 * @brief A scene seen by a camera, ready to be drawn: its triangles are in the picture, cut by the near plane. Made once for a frame, then render() can be called for any region, from several threads.
 **/
class PreparedScene
{
public:

    PreparedScene(const Scene& scene, const Camera& camera, const RectI& format);

    ~PreparedScene();

    /// The pixels that the scene may cover
    const RectI& getBounds() const;

    /// Whether the other scene has the same faces at the same places in the picture: with the same images on
    /// them, the two give the same picture (two samples of a motion blur in which nothing moved).
    bool sameFaces(const PreparedScene& other) const;

    /**
     * @brief Draws the pixels of roi. rgba: 4 floats per pixel, premultiplied, rowBytes... rows of roi.width()
     * pixels from the bottom row up; depth (optional): 1 float per pixel, 1 / the distance to the nearest
     * surface, 0 where there is none. Both are overwritten. aborted (optional) is polled between rows: the
     * function returns false as soon as it gives true.
     **/
    bool render(const RectI& roi, const RenderSettings& settings, float* rgba, float* depth, bool (*aborted)(void*), void* abortedData) const;

    /// The same, with the other things that can be known of each pixel
    bool render(const RectI& roi, const RenderSettings& settings, float* rgba, const RenderOutputs& outputs, bool (*aborted)(void*), void* abortedData) const;

private:

    struct Implementation;
    std::unique_ptr<Implementation> _imp;
};

typedef std::shared_ptr<const PreparedScene> PreparedSceneConstPtr;
} // namespace Geo3D

NATRON_NAMESPACE_EXIT

#endif // Engine_Geo3D_h
