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

#include "GeoNodes.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QMutexLocker>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Format.h"
#include "Engine/Image.h"
#include "Engine/KnobFile.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeMetadata.h"
#include "Engine/Project.h"

NATRON_NAMESPACE_ENTER

namespace {
/// The scenes that a ScanlineRender keeps ready: one per frame being rendered at the same time is enough, and
/// each holds the images of its textures.
const std::size_t kPreparedScenesMax = 4;

ChoiceOption
option(const char* id,
       const QString& help = QString() )
{
    return ChoiceOption( id, "", help.toStdString() );
}

KnobDoublePtr
makeDouble(Geo3DEffect* effect,
           const KnobPagePtr& page,
           const char* name,
           const QString& label,
           int dimension,
           double defaultValue,
           const QString& hint)
{
    KnobDoublePtr knob = AppManager::createKnob<KnobDouble>(effect, label, dimension);

    knob->setName(name);
    for (int i = 0; i < dimension; ++i) {
        knob->setDefaultValue(defaultValue, i);
    }
    knob->setHintToolTip(hint);
    page->addKnob(knob);

    return knob;
}

KnobChoicePtr
makeChoice(EffectInstance* effect,
           const KnobPagePtr& page,
           const char* name,
           const QString& label,
           const std::vector<ChoiceOption>& options,
           int defaultValue,
           const QString& hint)
{
    KnobChoicePtr knob = AppManager::createKnob<KnobChoice>(effect, label);

    knob->setName(name);
    knob->populateChoices(options);
    knob->setDefaultValue(defaultValue);
    knob->setHintToolTip(hint);
    page->addKnob(knob);

    return knob;
}

KnobBoolPtr
makeBool(EffectInstance* effect,
         const KnobPagePtr& page,
         const char* name,
         const QString& label,
         bool defaultValue,
         const QString& hint)
{
    KnobBoolPtr knob = AppManager::createKnob<KnobBool>(effect, label);

    knob->setName(name);
    knob->setDefaultValue(defaultValue);
    knob->setHintToolTip(hint);
    page->addKnob(knob);

    return knob;
}

KnobIntPtr
makeInt(EffectInstance* effect,
        const KnobPagePtr& page,
        const char* name,
        const QString& label,
        int defaultValue,
        int minimum,
        const QString& hint)
{
    KnobIntPtr knob = AppManager::createKnob<KnobInt>(effect, label);

    knob->setName(name);
    knob->setDefaultValue(defaultValue);
    knob->setMinimum(minimum);
    knob->setHintToolTip(hint);
    page->addKnob(knob);

    return knob;
}

QString
labelOf(const EffectInstance* effect)
{
    return QString::fromUtf8( effect->getNode()->getLabel().c_str() );
}

/// The pixels of a texture: a copy of the image, so that a scene that is kept ready holds neither a lock on an
/// image of the cache (the cache could not then be cleared) nor pixels that the cache may move.
struct TexturePixels
{
    std::vector<float> data;
};

bool
abortedCallback(void* effect)
{
    return static_cast<const EffectInstance*>(effect)->aborted();
}
} // namespace

// ------------------------------------------------------------------------------------------ Geo3DEffect

Geo3DEffect::Geo3DEffect(NodePtr n)
    : EffectInstance(n)
    , _textureMutex()
    , _textures()
{
    setSupportsRenderScaleMaybe(eSupportsYes);
}

Geo3DEffect::~Geo3DEffect()
{
}

void
Geo3DEffect::purgeCaches()
{
    {
        QMutexLocker k(&_textureMutex);
        _textures.clear();
    }
    EffectInstance::purgeCaches();
}

EffectInstancePtr
Geo3DEffect::upstream(const EffectInstance* effect,
                      int inputNb,
                      double* time,
                      ViewIdx* view)
{
    EffectInstancePtr source = effect->getInput(inputNb);

    // The guard is only against a cycle, which the graph does not allow
    for (int guard = 0; source && guard < 1000000; ++guard) {
        NodePtr node = source->getNode();
        int next = -1;
        if ( node->isNodeDisabled() ) {
            next = node->getPreferredInput();
        } else {
            if ( dynamic_cast<Geo3DEffect*>( source.get() ) ) {
                return source;
            }
            double identityTime = *time;
            ViewIdx identityView = *view;
            bool identity = false;
            try {
                identity = source->isIdentity_public(false, source->getRenderHash(), *time, RenderScale(), RectI(0, 0, 1, 1), *view,
                                                     &identityTime, &identityView, &next);
            } catch (...) {
                identity = false;
            }
            if ( !identity || (next < 0) ) {
                return source;
            }
            *time = identityTime;
            *view = identityView;
        }
        source = (next >= 0) ? source->getInput(next) : EffectInstancePtr();
    }

    return EffectInstancePtr();
}

void
Geo3DEffect::addAcceptedComponents(int /*inputNb*/,
                                   std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
}

void
Geo3DEffect::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthFloat);
}

bool
Geo3DEffect::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                            bool* /*defaultG*/,
                                            bool* /*defaultB*/,
                                            bool* /*defaultA*/) const
{
    return false;
}

FramesNeededMap
Geo3DEffect::getFramesNeeded(double /*time*/,
                             ViewIdx /*view*/)
{
    return FramesNeededMap();
}

StatusEnum
Geo3DEffect::getRegionOfDefinition(U64 /*hash*/,
                                   double /*time*/,
                                   const RenderScale & /*scale*/,
                                   ViewIdx /*view*/,
                                   RectD* rod)
{
    Format format;

    getApp()->getProject()->getProjectDefaultFormat(&format);
    *rod = format.toCanonicalFormat();

    return eStatusOK;
}

StatusEnum
Geo3DEffect::getPreferredMetadata(NodeMetadata& metadata)
{
    Format format;

    getApp()->getProject()->getProjectDefaultFormat(&format);
    metadata.setOutputFormat(format);
    metadata.setOutputPremult(eImagePremultiplicationPremultiplied);

    return eStatusOK;
}

StatusEnum
Geo3DEffect::render(const RenderActionArgs& args)
{
    for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator it = args.outputPlanes.begin(); it != args.outputPlanes.end(); ++it) {
        if (it->second) {
            it->second->fillZero(args.roi);
        }
    }

    return eStatusOK;
}

void
Geo3DEffect::TransformKnobs::create(Geo3DEffect* effect,
                                    const KnobPagePtr& page)
{
    {
        std::vector<ChoiceOption> options;
        const char* const ids[6] = { "SRT", "STR", "RST", "RTS", "TSR", "TRS" };
        for (int i = 0; i < 6; ++i) {
            options.push_back( option(ids[i]) );
        }
        order = makeChoice( effect, page, "xform_order", tr("Transform order"), options, 0,
                            tr("The order in which the scale (S), the rotation (R) and the translation (T) are applied.") );
    }
    {
        std::vector<ChoiceOption> options;
        const char* const ids[6] = { "XYZ", "XZY", "YXZ", "YZX", "ZXY", "ZYX" };
        for (int i = 0; i < 6; ++i) {
            options.push_back( option(ids[i]) );
        }
        rotationOrder = makeChoice( effect, page, "rot_order", tr("Rotation order"), options, 4,
                                    tr("The order in which the rotations about the three axes are applied.") );
    }
    translate = makeDouble( effect, page, "translate", tr("Translate"), 3, 0., tr("The translation along x, y and z.") );
    rotate = makeDouble( effect, page, "rotate", tr("Rotate"), 3, 0., tr("The rotation about the x, y and z axes, in degrees.") );
    scaling = makeDouble( effect, page, "scaling", tr("Scale"), 3, 1., tr("The scale along x, y and z.") );
    uniformScale = makeDouble( effect, page, "uniform_scale", tr("Uniform scale"), 1, 1., tr("Multiplies the scale along the three axes.") );
    skew = makeDouble( effect, page, "skew", tr("Skew"), 3, 0., tr("Three angles, in degrees, that shear x along y, y along x and y along z. "
                                                                    "The skew is done with the rotation, before it.") );
    pivot = makeDouble( effect, page, "pivot_translate", tr("Pivot"), 3, 0., tr("The point about which the rotation, the scale and the skew are done.") );
    pivotRotate = makeDouble( effect, page, "pivot_rotate", tr("Pivot rotate"), 3, 0.,
                              tr("Turns the axes along which the rotation, the scale and the skew are done: about x, then y, then z, in degrees.") );
    // The matrix is seldom looked at: in a group that is closed
    KnobGroupPtr group = AppManager::createKnob<KnobGroup>( effect, tr("Local matrix") );
    group->setName("local_matrix");
    group->setDefaultValue(false);
    group->setAnimationEnabled(false);
    page->addKnob(group);
    useMatrix = makeBool( effect, page, "useMatrix", tr("Specify matrix"), false,
                          tr("The transform is the matrix below instead of the parameters above.") );
    group->addKnob( useMatrix.lock() );
    for (int r = 0; r < 4; ++r) {
        for (int col = 0; col < 4; ++col) {
            // matrix11 ... matrix44: the row, then the column
            const std::string name = "matrix" + std::to_string(r + 1) + std::to_string(col + 1);
            KnobDoublePtr knob = makeDouble( effect, page, name.c_str(), tr("Matrix %1%2").arg(r + 1).arg(col + 1), 1, (r == col) ? 1. : 0.,
                                             tr("The number of this row and column of the matrix: the last column of the first "
                                                "three rows is the translation.") );
            if (col < 3) {
                knob->setAddNewLine(false);
            }
            group->addKnob(knob);
            matrix[r][col] = knob;
        }
    }
}

void
Geo3DEffect::LookKnobs::create(Geo3DEffect* effect,
                               const KnobPagePtr& page,
                               int defaultAxis)
{
    std::vector<ChoiceOption> options;
    const char* const ids[6] = { "-Z", "+Z", "-Y", "+Y", "-X", "+X" };

    for (int i = 0; i < 6; ++i) {
        options.push_back( option(ids[i]) );
    }
    axis = makeChoice( effect, page, "look_axis", tr("Look axis"), options, defaultAxis,
                       tr("With an axis connected to the look input: the axis that is turned towards it. "
                          "The rotation of the parameters and of the parent is then replaced.") );
}

Geo3D::Mat4
Geo3DEffect::applyLook(int inputNb,
                       const LookKnobs& knobs,
                       const GeoArgs& args,
                       const Geo3D::Mat4& world) const
{
    GeoArgs sourceArgs = args;
    EffectInstancePtr source = upstream(this, inputNb, &sourceArgs.time, &sourceArgs.view);

    if (!source) {
        return world;
    }
    const AxisEffect* axis = dynamic_cast<const AxisEffect*>( source.get() );
    if (!axis) {
        throw std::runtime_error( tr("%1 is not an axis or a camera: it cannot be connected to the look input of %2.")
                                  .arg( labelOf( source.get() ) ).arg( labelOf(this) ).toStdString() );
    }
    const Geo3D::Mat4 target = axis->getWorldMatrix(sourceArgs);

    return Geo3D::lookAt( world, Geo3D::Vec3(target.m[0][3], target.m[1][3], target.m[2][3]),
                          (Geo3D::LookAxisEnum)knobs.axis.lock()->getValueAtTime(args.time) );
}

Geo3D::Mat4
Geo3DEffect::TransformKnobs::getMatrix(double time) const
{
    if ( useMatrix.lock()->getValueAtTime(time) ) {
        Geo3D::Mat4 m;
        for (int r = 0; r < 4; ++r) {
            for (int col = 0; col < 4; ++col) {
                m.m[r][col] = matrix[r][col].lock()->getValueAtTime(time);
            }
        }

        return m;
    }
    Geo3D::TransformParams p;

    p.order = (Geo3D::TransformOrderEnum)order.lock()->getValueAtTime(time);
    p.rotationOrder = (Geo3D::RotationOrderEnum)rotationOrder.lock()->getValueAtTime(time);
    KnobDoublePtr t = translate.lock(), r = rotate.lock(), s = scaling.lock(), k = skew.lock(), pv = pivot.lock(), pr = pivotRotate.lock();
    for (int i = 0; i < 3; ++i) {
        p.translate[i] = t->getValueAtTime(time, i);
        p.rotate[i] = r->getValueAtTime(time, i);
        p.scale[i] = s->getValueAtTime(time, i);
        p.skew[i] = k->getValueAtTime(time, i);
        p.pivot[i] = pv->getValueAtTime(time, i);
        p.pivotRotate[i] = pr->getValueAtTime(time, i);
    }
    p.uniformScale = uniformScale.lock()->getValueAtTime(time);

    return Geo3D::makeTransform(p);
}

Geo3D::Mat4
Geo3DEffect::getAxisInput(int inputNb,
                          const GeoArgs& args) const
{
    GeoArgs sourceArgs = args;
    EffectInstancePtr source = upstream(this, inputNb, &sourceArgs.time, &sourceArgs.view);

    if (!source) {
        return Geo3D::Mat4();
    }
    const AxisEffect* axis = dynamic_cast<const AxisEffect*>( source.get() );
    if (!axis) {
        throw std::runtime_error( tr("%1 is not an axis or a camera: it cannot be connected to the axis input of %2.")
                                  .arg( labelOf( source.get() ) ).arg( labelOf(this) ).toStdString() );
    }

    return axis->getWorldMatrix(sourceArgs);
}

RectI
Geo3DEffect::getInputFormat(int inputNb,
                            double* pixelAspectRatio) const
{
    EffectInstancePtr input = getInput(inputNb);

    if (pixelAspectRatio) {
        *pixelAspectRatio = 1.;
    }
    if (input) {
        const RectI format = input->getOutputFormat();
        if ( !format.isNull() ) {
            if (pixelAspectRatio) {
                *pixelAspectRatio = input->getAspectRatio(-1);
            }

            return format;
        }
    }
    Format format;
    getApp()->getProject()->getProjectDefaultFormat(&format);
    if (pixelAspectRatio) {
        *pixelAspectRatio = format.getPixelAspectRatio();
    }

    return format;
}

Geo3D::TextureConstPtr
Geo3DEffect::getTextureInput(int inputNb,
                             const GeoArgs& args,
                             bool blackOutside)
{
    EffectInstancePtr input = getInput(inputNb);

    if ( !input || isAborted(args) ) {
        return Geo3D::TextureConstPtr();
    }
    const double time = args.hasImageTime ? args.imageTime : args.time;
    const U64 inputHash = input->getRenderHash();
    // The samples of a motion blur ask the same image one after the other: one copy for all. The lock is held
    // while the image is made, so that the threads of a render do not each make it.
    std::unique_ptr<QMutexLocker> locker;
    if (args.hasImageTime) {
        locker.reset( new QMutexLocker(&_textureMutex) );
        for (std::list<TextureEntry>::const_iterator it = _textures.begin(); it != _textures.end(); ++it) {
            if ( (it->hash == inputHash) && (it->time == time) && (it->view == (int)args.view) && (it->inputNb == inputNb) &&
                 (it->blackOutside == blackOutside) ) {
                return it->texture;
            }
        }
    }
    // All of the image, at full resolution
    RectD rod;
    bool isProjectFormat;
    if (input->getRegionOfDefinition_public(inputHash, time, RenderScale(), args.view, &rod, &isProjectFormat) == eStatusFailed) {
        throw std::runtime_error( tr("%1: the image of %2 cannot be made.").arg( labelOf(this) ).arg( labelOf( input.get() ) ).toStdString() );
    }
    std::shared_ptr<Geo3D::Texture> texture = std::make_shared<Geo3D::Texture>();
    texture->format = getInputFormat(inputNb);
    texture->blackOutside = blackOutside;
    if ( rod.isNull() ) {
        return texture;
    }
    RectI roiPixel;
    // mapToClipPrefs: float RGBA pixels, whatever the input makes
    ImagePtr image = getImage(inputNb, time, RenderScale(), args.view, &rod, NULL, true /*mapToClipPrefs*/,
                              true /*dontUpscale*/, eStorageModeRAM, NULL, &roiPixel);
    if (!image) {
        if ( isAborted(args) ) {
            return Geo3D::TextureConstPtr();
        }

        return texture;
    }
    if ( (image->getBitDepth() != eImageBitDepthFloat) || (image->getMipmapLevel() != 0) ) {
        throw std::runtime_error( tr("%1: the image of %2 is not a float image at full resolution.")
                                  .arg( labelOf(this) ).arg( labelOf( input.get() ) ).toStdString() );
    }
    std::shared_ptr<TexturePixels> pixels = std::make_shared<TexturePixels>();
    {
        Image::ReadAccess access( image.get() );
        const RectI bounds = image->getBounds();
        const int nComps = (int)image->getComponentsCount();
        const float* src = (const float*)access.pixelAt(bounds.x1, bounds.y1);
        if ( src && !bounds.isNull() ) {
            // the rows of an image follow each other
            pixels->data.assign(src, src + (std::size_t)bounds.width() * bounds.height() * nComps);
            texture->bounds = bounds;
            texture->nComps = nComps;
            texture->pixels = &pixels->data[0];
            texture->keepAlive = pixels;
        }
    }
    if (locker) {
        TextureEntry entry;
        entry.hash = inputHash;
        entry.time = time;
        entry.view = (int)args.view;
        entry.inputNb = inputNb;
        entry.blackOutside = blackOutside;
        entry.texture = texture;
        _textures.push_front(entry);
        while (_textures.size() > 2) {
            _textures.pop_back();
        }
    }

    return texture;
} // Geo3DEffect::getTextureInput

Geo3D::MaterialConstPtr
Geo3DEffect::getMaterialInput(int inputNb,
                              const GeoArgs& args,
                              bool blackOutside)
{
    GeoArgs sourceArgs = args;
    EffectInstancePtr source = upstream(this, inputNb, &sourceArgs.time, &sourceArgs.view);

    if (!source) {
        return Geo3D::MaterialConstPtr();
    }
    MaterialEffect* material = dynamic_cast<MaterialEffect*>( source.get() );
    if (material) {
        return material->getMaterial(sourceArgs);
    }
    if ( dynamic_cast<Geo3DEffect*>( source.get() ) ) {
        throw std::runtime_error( tr("%1 does not make an image or a material: it cannot be connected to the image input of %2.")
                                  .arg( labelOf( source.get() ) ).arg( labelOf(this) ).toStdString() );
    }
    Geo3D::TextureConstPtr texture = getTextureInput(inputNb, args, blackOutside);
    if (!texture) {
        return Geo3D::MaterialConstPtr();
    }

    return std::make_shared<Geo3D::TextureMaterial>(texture);
}

// ------------------------------------------------------------------------------------------ Axis, Camera

Geo3D::Mat4
AxisEffect::getWorldMatrix(const GeoArgs& args) const
{
    return applyLook( 1, _look, args, getAxisInput(0, args) * _transform.getMatrix(args.time) );
}

void
AxisEffect::createAxisKnobs(const KnobPagePtr& page,
                            int defaultLookAxis)
{
    _transform.create(this, page);
    _look.create(this, page, defaultLookAxis);
}

std::string
Axis::getPluginDescription() const
{
    return tr("A place in the 3D scene. Connect it to the axis input of a camera, of a TransformGeo or of another axis: "
              "they then move with it. Its inputs: another axis, its parent; look, an axis that it turns towards.").toStdString();
}

int
Axis::getNInputs() const
{
    return 2;
}

std::string
Axis::getInputLabel(int inputNb) const
{
    return (inputNb == 0) ? "axis" : "look";
}

void
Axis::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    createAxisKnobs(page, Geo3D::eLookAxisPlusZ);
}

std::string
Camera::getPluginDescription() const
{
    return tr("A camera of the 3D scene, for ScanlineRender and Project3D. It looks down its -Z axis. "
              "Its inputs: an axis, its parent; look, an axis that it turns towards.").toStdString();
}

int
Camera::getNInputs() const
{
    return 2;
}

std::string
Camera::getInputLabel(int inputNb) const
{
    return (inputNb == 0) ? "axis" : "look";
}

void
Camera::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    createAxisKnobs(page, Geo3D::eLookAxisMinusZ);
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "perspective", tr("What is far is smaller.") ) );
        options.push_back( option( "orthographic", tr("The size does not depend on the distance.") ) );
        _projection = makeChoice( this, page, "projection_mode", tr("Projection"), options, 0, tr("How the camera sees the scene.") );
    }
    _focal = makeDouble( this, page, "focal", tr("Focal length"), 1, 50., tr("The focal length of the lens, in the unit of the apertures.") );
    _hAperture = makeDouble( this, page, "haperture", tr("Horizontal aperture"), 1, 24.576,
                             tr("The width of the film back: the width of the picture is what a lens of this focal length sees on it.") );
    _vAperture = makeDouble( this, page, "vaperture", tr("Vertical aperture"), 1, 18.672,
                             tr("The height of the film back. The picture keeps square pixels: only the horizontal aperture sets its size.") );
    _near = makeDouble( this, page, "near", tr("Near"), 1, 0.1, tr("What is nearer than this distance is not seen.") );
    _far = makeDouble( this, page, "far", tr("Far"), 1, 10000., tr("What is farther than this distance is not seen.") );
    _winTranslate = makeDouble( this, page, "win_translate", tr("Window translate"), 2, 0.,
                                tr("Moves the picture in the window of the camera, in units of half the width of the picture.") );
    _winScale = makeDouble( this, page, "win_scale", tr("Window scale"), 2, 1., tr("Scales the window of the camera: more than 1 sees more.") );
    _winRoll = makeDouble( this, page, "winroll", tr("Window roll"), 1, 0., tr("Rotates the window of the camera, in degrees.") );
}

Geo3D::Camera
Camera::getCamera(const GeoArgs& args) const
{
    Geo3D::Camera camera;
    const double time = args.time;

    camera.world = getWorldMatrix(args);
    camera.projection = (_projection.lock()->getValueAtTime(time) == 1) ? Geo3D::eProjectionOrthographic : Geo3D::eProjectionPerspective;
    camera.focal = _focal.lock()->getValueAtTime(time);
    camera.hAperture = _hAperture.lock()->getValueAtTime(time);
    camera.vAperture = _vAperture.lock()->getValueAtTime(time);
    camera.nearPlane = _near.lock()->getValueAtTime(time);
    camera.farPlane = _far.lock()->getValueAtTime(time);
    for (int i = 0; i < 2; ++i) {
        camera.winTranslate[i] = _winTranslate.lock()->getValueAtTime(time, i);
        camera.winScale[i] = _winScale.lock()->getValueAtTime(time, i);
    }
    camera.winRoll = _winRoll.lock()->getValueAtTime(time);

    return camera;
}

// ------------------------------------------------------------------------------------------ objects

Geo3D::SceneConstPtr
GeoEffect::getSceneInput(int inputNb,
                         const GeoArgs& args) const
{
    GeoArgs sourceArgs = args;
    EffectInstancePtr source = upstream(this, inputNb, &sourceArgs.time, &sourceArgs.view);

    if ( !source || isAborted(args) ) {
        return Geo3D::SceneConstPtr();
    }
    GeoEffect* geo = dynamic_cast<GeoEffect*>( source.get() );
    if (!geo) {
        throw std::runtime_error( tr("%1 is not a 3D object: it cannot be connected to %2.")
                                  .arg( labelOf( source.get() ) ).arg( labelOf(this) ).toStdString() );
    }

    return geo->getScene(sourceArgs);
}

void
PrimitiveEffect::createPrimitiveKnobs(const KnobPagePtr& page,
                                      int rows,
                                      int columns)
{
    _rows = makeInt( this, page, "rows", tr("Rows"), rows, 1, tr("The number of faces of the object from bottom to top.") );
    _columns = makeInt( this, page, "columns", tr("Columns"), columns, 1, tr("The number of faces of the object from left to right.") );
}

Geo3D::SceneConstPtr
PrimitiveEffect::getScene(const GeoArgs& args)
{
    if ( isAborted(args) ) {
        return Geo3D::SceneConstPtr();
    }
    std::shared_ptr<Geo3D::Scene> scene = std::make_shared<Geo3D::Scene>();
    Geo3D::Object object;
    Geo3D::Mat4 local;
    object.mesh = makeMesh(args, &local);
    object.world = _transform.getMatrix(args.time) * local;
    object.material = getMaterialInput( 0, args, isImageBlackOutside(args.time) );
    if ( isAborted(args) ) {
        return Geo3D::SceneConstPtr();
    }
    if (!object.material) {
        // An object without an image is opaque and black
        object.material = std::make_shared<Geo3D::ConstantMaterial>(0.f, 0.f, 0.f, 1.f);
    }
    scene->objects.push_back(object);

    return scene;
}

std::string
Card::getPluginDescription() const
{
    return tr("A flat rectangle of the 3D scene that shows the image of its input. It is 1 wide, and as high as the "
              "image is, so that the image is not stretched.").toStdString();
}

int
Card::getNInputs() const
{
    return 1;
}

std::string
Card::getInputLabel(int /*inputNb*/) const
{
    return "img";
}

void
Card::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "XY", tr("Upright, facing +Z.") ) );
        options.push_back( option( "YZ", tr("Upright, facing -X.") ) );
        options.push_back( option( "ZX", tr("Flat on the ground, facing down.") ) );
        _orientation = makeChoice( this, page, "orientation", tr("Orientation"), options, 0, tr("The plane of the card.") );
    }
    _imageAspect = makeBool( this, page, "image_aspect", tr("Image aspect"), true,
                             tr("The card has the proportions of the image. Unchecked, it is a square.") );
    createPrimitiveKnobs(page, 8, 8);
    _z = makeDouble( this, page, "z", tr("Z"), 1, 0.,
                     tr("Puts the card at this distance down the -Z axis, at the size at which it fills the picture of a "
                        "camera at the origin with the lens below.") );
    _lensFocal = makeDouble( this, page, "lens_in_focal", tr("Lens-in focal"), 1, 1., tr("The focal length of the lens that the card fills at the distance Z.") );
    _lensHAperture = makeDouble( this, page, "lens_in_haperture", tr("Lens-in H aperture"), 1, 1.,
                                 tr("The horizontal aperture of the lens that the card fills at the distance Z.") );
    _blackOutside = makeBool( this, page, "black_outside", tr("Black outside"), false,
                              tr("The card has a transparent border around its image: the edges of the image are filtered like "
                                 "its inside, instead of being cut at the pixels of the picture.") );
    _transform.create(this, page);
}

bool
Card::isImageBlackOutside(double time) const
{
    return _blackOutside.lock()->getValueAtTime(time);
}

Geo3D::MeshConstPtr
Card::makeMesh(const GeoArgs& args,
               Geo3D::Mat4* local)
{
    double height = 1.;

    if ( _imageAspect.lock()->getValueAtTime(args.time) ) {
        double par = 1.;
        const RectI format = getInputFormat(0, &par);
        if ( (format.width() > 0) && (par > 0.) ) {
            height = format.height() / (format.width() * par);
        }
    }
    const double z = _z.lock()->getValueAtTime(args.time);
    if (z != 0.) {
        const double focal = _lensFocal.lock()->getValueAtTime(args.time);
        const double aperture = _lensHAperture.lock()->getValueAtTime(args.time);
        const double scale = (focal != 0.) ? z * aperture / focal : 1.;
        *local = Geo3D::Mat4::translation(0., 0., -z) * Geo3D::Mat4::scaling(scale, scale, scale);
    }

    const int rows = _rows.lock()->getValueAtTime(args.time), columns = _columns.lock()->getValueAtTime(args.time);
    const int orientation = _orientation.lock()->getValueAtTime(args.time);
    const RectI image = getInputFormat(0);
    if ( !_blackOutside.lock()->getValueAtTime(args.time) || image.isNull() ) {
        return Geo3D::Mesh::makeCard(1., height, rows, columns, orientation);
    }
    // A border of transparent pixels around the image, wide enough for the filter of a picture drawn many times
    // smaller than the image: the image is between padX and 1 - padX of the width of the card
    const double border = 32.;
    const double padX = border / (image.width() + 2. * border), padY = border / (image.height() + 2. * border);
    std::shared_ptr<Geo3D::Mesh> mesh = Geo3D::Mesh::makeCard(1. / (1. - 2. * padX), height / (1. - 2. * padY), rows, columns, orientation);
    for (std::size_t i = 0; i + 1 < mesh->uvs.size(); i += 2) {
        mesh->uvs[i] = (mesh->uvs[i] - padX) / (1. - 2. * padX);
        mesh->uvs[i + 1] = (mesh->uvs[i + 1] - padY) / (1. - 2. * padY);
    }

    return mesh;
}

std::string
Sphere::getPluginDescription() const
{
    return tr("A sphere of the 3D scene, with the image of its input wrapped around it.").toStdString();
}

int
Sphere::getNInputs() const
{
    return 1;
}

std::string
Sphere::getInputLabel(int /*inputNb*/) const
{
    return "img";
}

void
Sphere::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    createPrimitiveKnobs(page, 30, 30);
    _radius = makeDouble( this, page, "radius", tr("Radius"), 1, 1., tr("The radius of the sphere.") );
    _uExtent = makeDouble( this, page, "u_extent", tr("U extent"), 1, 360., tr("How much of the turn around the sphere the image covers, in degrees, about the back of the sphere. "
                                                                             "The rest repeats the pixels of the edges of the image.") );
    _vExtent = makeDouble( this, page, "v_extent", tr("V extent"), 1, 180., tr("How much of the height of the sphere the image covers, in degrees, about the equator. "
                                                                             "The rest repeats the pixels of the edges of the image.") );
    _transform.create(this, page);
}

Geo3D::MeshConstPtr
Sphere::makeMesh(const GeoArgs& args,
                 Geo3D::Mat4* /*local*/)
{
    return Geo3D::Mesh::makeSphere( _radius.lock()->getValueAtTime(args.time), _rows.lock()->getValueAtTime(args.time),
                                    _columns.lock()->getValueAtTime(args.time), _uExtent.lock()->getValueAtTime(args.time),
                                    _vExtent.lock()->getValueAtTime(args.time) );
}

std::string
Cube::getPluginDescription() const
{
    return tr("A box of the 3D scene, with the image of its input on each face.").toStdString();
}

int
Cube::getNInputs() const
{
    return 1;
}

std::string
Cube::getInputLabel(int /*inputNb*/) const
{
    return "img";
}

void
Cube::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    createPrimitiveKnobs(page, 10, 10);
    KnobDoublePtr cube = makeDouble( this, page, "cube", tr("Cube"), 6, 0., tr("Two opposite corners of the box: x, y, z of the first, then of the second.") );
    for (int i = 0; i < 6; ++i) {
        cube->setDefaultValue(i < 3 ? -0.5 : 0.5, i);
    }
    _cube = cube;
    _transform.create(this, page);
}

Geo3D::MeshConstPtr
Cube::makeMesh(const GeoArgs& args,
               Geo3D::Mat4* /*local*/)
{
    KnobDoublePtr cube = _cube.lock();
    double v[6];

    for (int i = 0; i < 6; ++i) {
        v[i] = cube->getValueAtTime(args.time, i);
    }

    return Geo3D::Mesh::makeCube( Geo3D::Vec3( std::min(v[0], v[3]), std::min(v[1], v[4]), std::min(v[2], v[5]) ),
                                  Geo3D::Vec3( std::max(v[0], v[3]), std::max(v[1], v[4]), std::max(v[2], v[5]) ),
                                  _rows.lock()->getValueAtTime(args.time), _columns.lock()->getValueAtTime(args.time) );
}

std::string
Cylinder::getPluginDescription() const
{
    return tr("A cylinder of the 3D scene about the Y axis, with the image of its input wrapped around it.").toStdString();
}

int
Cylinder::getNInputs() const
{
    return 1;
}

std::string
Cylinder::getInputLabel(int /*inputNb*/) const
{
    return "img";
}

void
Cylinder::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    createPrimitiveKnobs(page, 1, 30);
    _radius = makeDouble( this, page, "radius", tr("Radius"), 1, 1., tr("The radius of the cylinder.") );
    _height = makeDouble( this, page, "height", tr("Height"), 1, 2., tr("The height of the cylinder.") );
    _uExtent = makeDouble( this, page, "u_extent", tr("U extent"), 1, 360., tr("How much of the turn around the cylinder the image covers, in degrees, "
                                                                               "about the back of the cylinder. The rest repeats the pixels of the edges of the image.") );
    _closeTop = makeBool( this, page, "close_top", tr("Close top"), false, tr("Closes the top of the cylinder with a disc.") );
    _closeBottom = makeBool( this, page, "close_bottom", tr("Close bottom"), false, tr("Closes the bottom of the cylinder with a disc.") );
    _transform.create(this, page);
}

Geo3D::MeshConstPtr
Cylinder::makeMesh(const GeoArgs& args,
                   Geo3D::Mat4* /*local*/)
{
    return Geo3D::Mesh::makeCylinder( _radius.lock()->getValueAtTime(args.time), _height.lock()->getValueAtTime(args.time),
                                      _rows.lock()->getValueAtTime(args.time), _columns.lock()->getValueAtTime(args.time),
                                      _uExtent.lock()->getValueAtTime(args.time), _closeTop.lock()->getValueAtTime(args.time), _closeBottom.lock()->getValueAtTime(args.time) );
}

std::string
ReadGeo::getPluginDescription() const
{
    return tr("An object of the 3D scene read from a Wavefront .obj file, with the image of its input put on it "
              "where the texture coordinates of the file say. The groups and the materials of the file are not "
              "looked at: all its faces are one object.").toStdString();
}

int
ReadGeo::getNInputs() const
{
    return 1;
}

std::string
ReadGeo::getInputLabel(int /*inputNb*/) const
{
    return "img";
}

void
ReadGeo::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobFilePtr file = AppManager::createKnob<KnobFile>( this, tr("File") );

    file->setName("file");
    file->setHintToolTip( tr("The Wavefront .obj file of the object.") );
    file->setAnimationEnabled(false);
    page->addKnob(file);
    _file = file;
    _meshSize = _meshDate = -1;
    _transform.create(this, page);
}

Geo3D::MeshConstPtr
ReadGeo::makeMesh(const GeoArgs& /*args*/,
                  Geo3D::Mat4* /*local*/)
{
    std::string path = _file.lock()->getValue();

    if ( path.empty() ) {
        throw std::runtime_error( tr("%1: no file").arg( QString::fromUtf8( getNode()->getLabel().c_str() ) ).toStdString() );
    }
    getApp()->getProject()->canonicalizePath(path);
    const QFileInfo info( QString::fromUtf8( path.c_str() ) );
    const qint64 size = info.exists() ? info.size() : -1;
    const qint64 date = info.exists() ? info.lastModified().toMSecsSinceEpoch() : -1;
    QMutexLocker locker(&_meshMutex);
    if ( !_mesh || (path != _meshPath) || (size != _meshSize) || (date != _meshDate) ) {
        _mesh.reset();
        _mesh = Geo3D::Mesh::readObj(path);
        _meshPath = path;
        _meshSize = size;
        _meshDate = date;
    }

    return _mesh;
}

std::string
TransformGeo::getPluginDescription() const
{
    return tr("Moves the objects of its first input. An axis connected to the second input is the parent of the "
              "transform: the objects also move with it. An axis connected to the third is what they turn towards.").toStdString();
}

int
TransformGeo::getNInputs() const
{
    return 3;
}

std::string
TransformGeo::getInputLabel(int inputNb) const
{
    return (inputNb == 0) ? "obj" : (inputNb == 1) ? "axis" : "look";
}

void
TransformGeo::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    _transform.create(this, page);
    _look.create(this, page, Geo3D::eLookAxisPlusZ);
}

Geo3D::SceneConstPtr
TransformGeo::getScene(const GeoArgs& args)
{
    Geo3D::SceneConstPtr input = getSceneInput(0, args);

    if (!input) {
        return input;
    }
    const Geo3D::Mat4 m = applyLook( 2, _look, args, getAxisInput(1, args) * _transform.getMatrix(args.time) );
    if ( m.isIdentity() ) {
        return input;
    }
    std::shared_ptr<Geo3D::Scene> scene = std::make_shared<Geo3D::Scene>(*input);
    scene->transform(m);

    return scene;
}

std::string
SceneNode::getPluginDescription() const
{
    return tr("Puts the objects of all its inputs in one scene, for ScanlineRender.").toStdString();
}

int
SceneNode::getNInputs() const
{
    return 16;
}

std::string
SceneNode::getInputLabel(int inputNb) const
{
    return QString::number(inputNb + 1).toStdString();
}

void
SceneNode::initializeKnobs()
{
}

Geo3D::SceneConstPtr
SceneNode::getScene(const GeoArgs& args)
{
    std::shared_ptr<Geo3D::Scene> scene = std::make_shared<Geo3D::Scene>();

    for (int i = 0; i < getNInputs(); ++i) {
        Geo3D::SceneConstPtr input = getSceneInput(i, args);
        if ( isAborted(args) ) {
            return Geo3D::SceneConstPtr();
        }
        if (input) {
            scene->append(*input);
        }
    }

    return scene;
}

// ------------------------------------------------------------------------------------------ materials

std::string
Project3D::getPluginDescription() const
{
    return tr("Projects the image of its first input through the camera of its second input, as a slide projector. "
              "Connect it to the image input of the objects that receive the projection.").toStdString();
}

int
Project3D::getNInputs() const
{
    return 2;
}

std::string
Project3D::getInputLabel(int inputNb) const
{
    return (inputNb == 0) ? "img" : "cam";
}

void
Project3D::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    std::vector<ChoiceOption> options;

    options.push_back( option( "both", tr("All the surfaces.") ) );
    options.push_back( option( "front", tr("Only the surfaces whose visible side is turned towards the camera of the projection.") ) );
    options.push_back( option( "back", tr("Only the surfaces whose visible side is turned away from the camera of the projection.") ) );
    _projectOn = makeChoice( this, page, "project_on", tr("Project on"), options, 0, tr("The surfaces that receive the image.") );
    _crop = makeBool( this, page, "crop", tr("Crop"), true, tr("Nothing is projected outside the frame of the image.") );
}

Geo3D::MaterialConstPtr
Project3D::getMaterial(const GeoArgs& args)
{
    GeoArgs cameraArgs = args;
    EffectInstancePtr source = upstream(this, 1, &cameraArgs.time, &cameraArgs.view);
    const Camera* camera = dynamic_cast<const Camera*>( source.get() );

    if (source && !camera) {
        throw std::runtime_error( tr("%1 is not a camera: it cannot be connected to the cam input of %2.")
                                  .arg( labelOf( source.get() ) ).arg( labelOf(this) ).toStdString() );
    }
    Geo3D::TextureConstPtr texture = getTextureInput(0, args);
    if ( isAborted(args) ) {
        return Geo3D::MaterialConstPtr();
    }
    if (!camera || !texture) {
        // nothing is projected
        return std::make_shared<Geo3D::ConstantMaterial>(0.f, 0.f, 0.f, 0.f);
    }

    return std::make_shared<Geo3D::ProjectionMaterial>( texture, camera->getCamera(cameraArgs),
                                                        (Geo3D::ProjectOnEnum)_projectOn.lock()->getValueAtTime(args.time),
                                                        _crop.lock()->getValueAtTime(args.time) );
}

std::string
MergeMat::getPluginDescription() const
{
    return tr("Merges two materials (images or projections) on the objects: A over B and the like.").toStdString();
}

int
MergeMat::getNInputs() const
{
    return 2;
}

std::string
MergeMat::getInputLabel(int inputNb) const
{
    return (inputNb == 0) ? "B" : "A";
}

void
MergeMat::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    std::vector<ChoiceOption> options;

    options.push_back( option( "none", tr("B only.") ) );
    options.push_back( option( "replace", tr("A only.") ) );
    options.push_back( option( "over", tr("A over B.") ) );
    options.push_back( option( "stencil", tr("B where A is not.") ) );
    options.push_back( option( "mask", tr("B where A is.") ) );
    options.push_back( option( "plus", tr("A + B.") ) );
    options.push_back( option( "max", tr("The largest of A and B.") ) );
    options.push_back( option( "min", tr("The smallest of A and B.") ) );
    _operation = makeChoice( this, page, "operation", tr("Operation"), options, 2, tr("How A is merged with B.") );
}

Geo3D::MaterialConstPtr
MergeMat::getMaterial(const GeoArgs& args)
{
    Geo3D::MaterialConstPtr b = getMaterialInput(0, args);
    Geo3D::MaterialConstPtr a = getMaterialInput(1, args);

    if ( isAborted(args) ) {
        return Geo3D::MaterialConstPtr();
    }
    if (!a) {
        return b;
    }

    return std::make_shared<Geo3D::MergedMaterial>( a, b, (Geo3D::MaterialMergeEnum)_operation.lock()->getValueAtTime(args.time) );
}

// ------------------------------------------------------------------------------------------ ScanlineRender

ScanlineRender::ScanlineRender(NodePtr n)
    : EffectInstance(n)
    , _preparedMutex()
    , _prepared()
{
    // The scene is drawn at full resolution: the host makes the smaller images
    setSupportsRenderScaleMaybe(eSupportsNo);
}

ScanlineRender::~ScanlineRender()
{
}

std::string
ScanlineRender::getPluginDescription() const
{
    return tr("Makes the image of a 3D scene seen by a camera. Inputs: bg, the background, which gives the format of "
              "the image and over which the scene is drawn; obj/scn, an object or a Scene; cam, the camera.").toStdString();
}

std::string
ScanlineRender::getInputLabel(int inputNb) const
{
    switch (inputNb) {
    case 0:

        return "bg";
    case 1:

        return "obj/scn";
    default:

        return "cam";
    }
}

void
ScanlineRender::addAcceptedComponents(int /*inputNb*/,
                                      std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
}

void
ScanlineRender::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthFloat);
}

bool
ScanlineRender::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                               bool* /*defaultG*/,
                                               bool* /*defaultB*/,
                                               bool* /*defaultA*/) const
{
    return false;
}

void
ScanlineRender::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );

    _transparency = makeBool( this, page, "transparency", tr("Transparency"), true,
                              tr("The surfaces let what is behind them show through where the alpha of their image is under 1. "
                                 "Unchecked, every surface is opaque: it hides what is behind it and its alpha is 1.") );
    {
        std::vector<ChoiceOption> options;
        const char* const ids[9] = { "impulse", "bilinear", "cubic", "Keys", "Simon", "Rifman", "Mitchell", "Parzen", "notch" };
        for (int i = 0; i < 9; ++i) {
            options.push_back( option(ids[i]) );
        }
        _filter = makeChoice( this, page, "filter", tr("Filter"), options, 2, tr("How the images of the objects are resampled.") );
    }
    _filterAlongRows = makeBool( this, page, "filter_2d", tr("Filter as a 2D transform"), false,
                                 tr("The images of the objects are resampled as a 2D transform resamples a picture, one row "
                                    "of the picture after the other, instead of over what each pixel of the picture covers "
                                    "of them. A picture that is only turned stays as sharp as it was. For a card that is "
                                    "there to move a picture, not for the objects of a scene.") );
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "none", tr("Each pixel is the scene at its centre.") ) );
        options.push_back( option( "low", tr("The mean of 5 places of the pixel.") ) );
        options.push_back( option( "medium", tr("The mean of 9 places of the pixel.") ) );
        options.push_back( option( "high", tr("The mean of 13 places of the pixel.") ) );
        _antialiasing = makeChoice( this, page, "antialiasing", tr("Antialiasing"), options, 0,
                                    tr("Softens the edges of the objects: the scene is drawn at several places of each "
                                       "pixel, and the pictures are averaged. The render takes that many times longer.") );
    }
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "render camera", tr("As the camera says.") ) );
        options.push_back( option("perspective") );
        options.push_back( option("orthographic") );
        _projection = makeChoice( this, page, "projection_mode", tr("Projection"), options, 0, tr("How the camera sees the scene.") );
    }
    _overscan = makeInt( this, page, "overscan", tr("Overscan"), 0, 0, tr("The scene is also drawn this many pixels around the format.") );
    _samples = makeInt( this, page, "samples", tr("Samples"), 1, 1,
                        tr("Motion blur: the scene is drawn this many times while the shutter is open, and the pictures are averaged. "
                           "The objects and the cameras move; the images on the objects are those of the frame.") );
    {
        KnobDoublePtr shutter = AppManager::createKnob<KnobDouble>(this, tr("Shutter"), 1);
        shutter->setName("shutter");
        shutter->setDefaultValue(0.5);
        shutter->setMinimum(0.);
        shutter->setHintToolTip( tr("How long the shutter is open, in frames.") );
        page->addKnob(shutter);
        _shutter = shutter;
    }
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "centred", tr("The shutter is open as long before the frame as after it.") ) );
        options.push_back( option( "start", tr("The shutter opens at the frame.") ) );
        options.push_back( option( "end", tr("The shutter closes at the frame.") ) );
        options.push_back( option( "custom", tr("The shutter opens at the frame plus the custom offset.") ) );
        _shutterOffset = makeChoice( this, page, "shutteroffset", tr("Shutter offset"), options, 1, tr("When the shutter opens.") );
    }
    {
        KnobDoublePtr offset = AppManager::createKnob<KnobDouble>(this, tr("Custom offset"), 1);
        offset->setName("shuttercustomoffset");
        offset->setDefaultValue(0.);
        offset->setHintToolTip( tr("With the custom shutter offset: when the shutter opens, in frames from the frame.") );
        page->addKnob(offset);
        _shutterCustomOffset = offset;
    }
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "off", tr("No motion vectors.") ) );
        options.push_back( option( "classic", tr("The move in pixels during half of the shutter time, where a change of the distance to "
                                                 "the camera is not counted as it should (the same as distance for what stays as far); "
                                                 "backwards with the shutter offsets centred and end.") ) );
        options.push_back( option( "velocity", tr("The move in pixels per frame.") ) );
        options.push_back( option( "distance", tr("The move in pixels during half of the shutter time.") ) );
        _motionVectorsType = makeChoice( this, page, "motion_vectors_type", tr("Motion vectors"), options, 1,
                                         tr("What the motion vector layer holds: for each pixel, how the point of the surface "
                                            "that is seen there moves in the picture (u to the right, v up) as the objects and "
                                            "the camera move. An object moves as a whole: a change of its shape is not followed.") );
    }
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "forward", tr("The layer forward (u, v).") ) );
        options.push_back( option( "backward", tr("The layer backward (u, v).") ) );
        options.push_back( option( "motion", tr("The layer forward (u, v).") ) );
        options.push_back( option( "none", tr("The motion vectors are not written.") ) );
        _motionChannel = makeChoice( this, page, "MB_channel", tr("Motion vector channels"), options, 0,
                                     tr("The layer that the motion vectors are written in.") );
    }
    _outputShaderVectors = makeBool( this, page, "output_shader_vectors", tr("Output vectors"), false,
                                     tr("Writes the position and the normal of the surface seen in each pixel, in the channels "
                                        "chosen below.") );
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "none", tr("Not written.") ) );
        options.push_back( option( "rgb", tr("In the red, green and blue of the picture, instead of the colours.") ) );
        options.push_back( option( "P", tr("The layer P (x, y, z).") ) );
        _positionChannel = makeChoice( this, page, "P_channel", tr("Surface point"), options, 0,
                                       tr("Where the position of the surface seen in each pixel is written, in the space of the scene.") );
    }
    {
        std::vector<ChoiceOption> options;
        options.push_back( option( "none", tr("Not written.") ) );
        options.push_back( option( "rgb", tr("In the red, green and blue of the picture, instead of the colours.") ) );
        options.push_back( option( "N", tr("The layer N (x, y, z).") ) );
        _normalChannel = makeChoice( this, page, "N_channel", tr("Surface normal"), options, 0,
                                     tr("Where the normal of the surface seen in each pixel is written, in the space of the scene, "
                                        "of length 1.") );
    }
} // ScanlineRender::initializeKnobs

Format
ScanlineRender::getFormat() const
{
    Format format;
    EffectInstancePtr bg = getInput(0);

    getApp()->getProject()->getProjectDefaultFormat(&format);
    if (bg) {
        const RectI f = bg->getOutputFormat();
        if ( !f.isNull() ) {
            format = Format( f, bg->getAspectRatio(-1) );
        }
    }

    return format;
}

FramesNeededMap
ScanlineRender::getFramesNeeded(double time,
                                ViewIdx view)
{
    FramesNeededMap ret;

    if ( getInput(0) ) {
        RangeD range;
        range.min = range.max = time;
        FrameRangesMap views;
        views.insert( std::make_pair( view, std::vector<RangeD>(1, range) ) );
        ret.insert( std::make_pair(0, views) );
    }

    return ret;
}

StatusEnum
ScanlineRender::getRegionOfDefinition(U64 /*hash*/,
                                      double time,
                                      const RenderScale & scale,
                                      ViewIdx view,
                                      RectD* rod)
{
    *rod = getFormat().toCanonicalFormat();
    const int overscan = _overscan.lock()->getValueAtTime(time);
    rod->x1 -= overscan;
    rod->y1 -= overscan;
    rod->x2 += overscan;
    rod->y2 += overscan;
    EffectInstancePtr bg = getInput(0);
    if (bg) {
        RectD bgRod;
        bool isProjectFormat;
        if ( (bg->getRegionOfDefinition_public(bg->getRenderHash(), time, scale, view, &bgRod, &isProjectFormat) != eStatusFailed) && !bgRod.isNull() ) {
            rod->merge(bgRod);
        }
    }

    return eStatusOK;
}

StatusEnum
ScanlineRender::getPreferredMetadata(NodeMetadata& metadata)
{
    const Format format = getFormat();

    metadata.setOutputFormat(format);
    metadata.setPixelAspectRatio( -1, format.getPixelAspectRatio() );
    metadata.setOutputPremult(eImagePremultiplicationPremultiplied);

    return eStatusOK;
}

// The layer depth, as an EXR file names it: one channel, Z
static const ImagePlaneDesc&
depthPlane()
{
    static const ImagePlaneDesc plane( "depth", "depth", "", std::vector<std::string>(1, "Z") );

    return plane;
}

// The motion layers, named as Nuke's: forward and backward, channels u and v
static const ImagePlaneDesc&
motionPlane(bool backward)
{
    static const char* const uv[2] = { "u", "v" };
    static const ImagePlaneDesc forwardPlane( "forward", "forward", "", std::vector<std::string>(uv, uv + 2) );
    static const ImagePlaneDesc backwardPlane( "backward", "backward", "", std::vector<std::string>(uv, uv + 2) );

    return backward ? backwardPlane : forwardPlane;
}

// The layers of the position and of the normal: P and N, channels x, y, z
static const ImagePlaneDesc&
vectorPlane(bool normal)
{
    static const char* const xyz[3] = { "x", "y", "z" };
    static const ImagePlaneDesc positionPlane( "P", "P", "", std::vector<std::string>(xyz, xyz + 3) );
    static const ImagePlaneDesc normalPlane( "N", "N", "", std::vector<std::string>(xyz, xyz + 3) );

    return normal ? normalPlane : positionPlane;
}

EffectInstance::ComponentsNeededStatusEnum
ScanlineRender::getComponentsNeededAndProduced(double time,
                                               ViewIdx view,
                                               EffectInstance::ComponentsNeededMap* comps,
                                               double* passThroughTime,
                                               int* passThroughView,
                                               int* passThroughInput)
{
    *passThroughTime = time;
    *passThroughView = view;
    *passThroughInput = getInput(0) ? 0 : -1;
    std::list<ImagePlaneDesc>& produced = (*comps)[-1];
    produced.push_back( ImagePlaneDesc::getRGBAComponents() );
    produced.push_back( depthPlane() );
    const int motionChannel = _motionChannel.lock()->getValueAtTime(time);
    if ( (_motionVectorsType.lock()->getValueAtTime(time) != 0) && (motionChannel != 3) ) {
        produced.push_back( motionPlane(motionChannel == 1) );
    }
    if ( _outputShaderVectors.lock()->getValueAtTime(time) ) {
        if (_positionChannel.lock()->getValueAtTime(time) == 2) {
            produced.push_back( vectorPlane(false) );
        }
        if (_normalChannel.lock()->getValueAtTime(time) == 2) {
            produced.push_back( vectorPlane(true) );
        }
    }
    (*comps)[0].push_back( ImagePlaneDesc::getRGBAComponents() );

    return eComponentsNeededStatusOK;
}

void
ScanlineRender::purgeCaches()
{
    {
        QMutexLocker k(&_preparedMutex);
        _prepared.clear();
    }
    EffectInstance::purgeCaches();
}

Geo3D::PreparedSceneConstPtr
ScanlineRender::getPreparedScene(double time,
                                 double imageTime,
                                 ViewIdx view,
                                 std::size_t keep)
{
    // The hash of the node covers its parameters and the hashes of its inputs
    const U64 hash = getRenderHash();
    // One thread makes the scene, the others of the same frame wait for it
    QMutexLocker k(&_preparedMutex);

    for (std::list<PreparedEntry>::iterator it = _prepared.begin(); it != _prepared.end(); ++it) {
        if ( (it->hash == hash) && (it->time == time) && (it->imageTime == imageTime) && (it->view == (int)view) ) {
            _prepared.splice(_prepared.begin(), _prepared, it);

            return _prepared.front().scene;
        }
    }
    GeoArgs args;
    args.time = time;
    args.view = view;
    args.requester = this;
    args.imageTime = imageTime;
    args.hasImageTime = (keep > 1);
    Geo3D::Scene empty;
    Geo3D::SceneConstPtr scene;
    Geo3D::Camera camera;
    bool hasCamera = false;
    {
        GeoArgs sourceArgs = args;
        EffectInstancePtr source = Geo3DEffect::upstream(this, 2, &sourceArgs.time, &sourceArgs.view);
        const Camera* cameraNode = dynamic_cast<const Camera*>( source.get() );
        if (source && !cameraNode) {
            throw std::runtime_error( tr("%1 is not a camera: it cannot be connected to the cam input of %2.")
                                      .arg( labelOf( source.get() ) ).arg( labelOf(this) ).toStdString() );
        }
        if (cameraNode) {
            camera = cameraNode->getCamera(sourceArgs);
            hasCamera = true;
        }
    }
    if (hasCamera) {
        GeoArgs sourceArgs = args;
        EffectInstancePtr source = Geo3DEffect::upstream(this, 1, &sourceArgs.time, &sourceArgs.view);
        GeoEffect* geo = dynamic_cast<GeoEffect*>( source.get() );
        if (source && !geo) {
            throw std::runtime_error( tr("%1 is not a 3D object: it cannot be connected to the obj/scn input of %2.")
                                      .arg( labelOf( source.get() ) ).arg( labelOf(this) ).toStdString() );
        }
        if (geo) {
            scene = geo->getScene(sourceArgs);
            if ( !scene || aborted() ) {
                return Geo3D::PreparedSceneConstPtr();
            }
        }
    }
    const int projection = _projection.lock()->getValueAtTime(time);
    if (projection == 1) {
        camera.projection = Geo3D::eProjectionPerspective;
    } else if (projection == 2) {
        camera.projection = Geo3D::eProjectionOrthographic;
    }
    PreparedEntry entry;
    entry.hash = hash;
    entry.time = time;
    entry.imageTime = imageTime;
    entry.view = (int)view;
    entry.scene = std::make_shared<Geo3D::PreparedScene>( scene ? *scene : empty, camera, getFormat() );
    _prepared.push_front(entry);
    while ( _prepared.size() > std::max(kPreparedScenesMax, keep) ) {
        _prepared.pop_back();
    }

    return entry.scene;
} // ScanlineRender::getPreparedScene

// Antialiasing: where a pixel is sampled, from its lower left corner (the samples have the same weight and stay in
// their pixel). Measured on Nuke: the alpha of a pixel that an edge crosses, the edge moved by 1/256 of a pixel
// then by bisection (repro/nuke_lab/aa_lab2.py, aa_lab5.py). The order is the one in which a surface that covers
// only some samples of a pixel chooses where it is looked at (aa_lab3.py, aa_lab4.py: an edge at 72 angles): the
// centre first. Medium is low and four more samples; among those four, and for some pairs of high, no edge tells
// the order.
static const double kAntialiasingLow[5][2] = {
    { 0.5, 0.5 }, { 0.165177, 0.935323 }, { 0.786438, 0.106499 }, { 0.085500, 0.307167 },
    { 0.959458, 0.641541 }
};
static const double kAntialiasingMedium[9][2] = {
    { 0.5, 0.5 }, { 0.165177, 0.935323 }, { 0.786438, 0.106499 }, { 0.085500, 0.307167 },
    { 0.959458, 0.641541 }, { 0.316205, 0.582097 }, { 0.420731, 0.182615 }, { 0.602249, 0.799134 },
    { 0.664215, 0.445595 }
};
static const double kAntialiasingHigh[13][2] = {
    { 0.5, 0.5 }, { 0.785558, 0.688436 }, { 0.388245, 0.775014 }, { 0.860173, 0.434308 },
    { 0.444077, 0.284798 }, { 0.419767, 0.029030 }, { 0.045029, 0.634084 }, { 0.638718, 0.909165 },
    { 0.192948, 0.135068 }, { 0.345815, 0.521790 }, { 0.605352, 0.489896 }, { 0.679265, 0.168801 },
    { 0.884115, 0.958496 }
};

StatusEnum
ScanlineRender::render(const RenderActionArgs& args)
{
    try {
        if ( args.mappedScale != RenderScale() ) {
            setPersistentMessage( eMessageTypeError, tr("The 3D scene is drawn at full resolution only.").toStdString() );

            return eStatusFailed;
        }
        Geo3D::RenderSettings settings;
        settings.filter = Geo3D::TextureFilter( (Geo3D::FilterEnum)_filter.lock()->getValueAtTime(args.time),
                                                _filterAlongRows.lock()->getValueAtTime(args.time) );
        settings.transparency = _transparency.lock()->getValueAtTime(args.time);

        const RectI& roi = args.roi;
        const int width = roi.width();
        std::vector<float> pixels( (std::size_t)width * roi.height() * 4 );
        // The layer depth, if it is asked for: 1 / the distance of the nearest surface, 0 where there is none.
        // With antialiasing, a surface that covers only some samples of a pixel gives the nearest of them.
        std::vector<float> depth;
        for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator it = args.outputPlanes.begin(); it != args.outputPlanes.end(); ++it) {
            if ( it->first.getPlaneID() == depthPlane().getPlaneID() ) {
                depth.resize( (std::size_t)width * roi.height() );
            }
        }
        float* const depthPixels = depth.empty() ? NULL : &depth[0];
        // The motion vectors, the position and the normal of the surface seen in each pixel, if they are asked for
        const std::size_t nPixels = (std::size_t)width * roi.height();
        const int motionType = _motionVectorsType.lock()->getValueAtTime(args.time);
        const int motionChannel = _motionChannel.lock()->getValueAtTime(args.time);
        const bool shaderVectors = _outputShaderVectors.lock()->getValueAtTime(args.time);
        const int positionChannel = shaderVectors ? _positionChannel.lock()->getValueAtTime(args.time) : 0;
        const int normalChannel = shaderVectors ? _normalChannel.lock()->getValueAtTime(args.time) : 0;
        std::vector<float> motion, position, normal;
        for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator it = args.outputPlanes.begin(); it != args.outputPlanes.end(); ++it) {
            const std::string plane = it->first.getPlaneID();
            if ( (motionType != 0) && (motionChannel != 3) && ( plane == motionPlane(motionChannel == 1).getPlaneID() ) ) {
                motion.resize(nPixels * 2);
            }
            if ( ( (positionChannel == 2) && ( plane == vectorPlane(false).getPlaneID() ) ) || ( (positionChannel == 1) && it->first.isColorPlane() ) ) {
                position.resize(nPixels * 3);
            }
            if ( ( (normalChannel == 2) && ( plane == vectorPlane(true).getPlaneID() ) ) || ( (normalChannel == 1) && it->first.isColorPlane() ) ) {
                normal.resize(nPixels * 3);
            }
        }
        Geo3D::RenderOutputs outputs;
        outputs.depth = depthPixels;
        outputs.position = position.empty() ? NULL : &position[0];
        outputs.normal = normal.empty() ? NULL : &normal[0];
        outputs.motion = motion.empty() ? NULL : &motion[0];
        const bool hasVectors = outputs.position || outputs.normal || outputs.motion;
        // Antialiasing: each pixel is the mean of the scene at several places of the pixel
        const double (*places)[2] = NULL;
        int nPlaces = 1;
        switch ( _antialiasing.lock()->getValueAtTime(args.time) ) {
        case 1:
            places = kAntialiasingLow;
            nPlaces = 5;
            break;
        case 2:
            places = kAntialiasingMedium;
            nPlaces = 9;
            break;
        case 3:
            places = kAntialiasingHigh;
            nPlaces = 13;
            break;
        default:
            break;
        }
        if (places) {
            settings.samples = &places[0][0];
            settings.nSamples = nPlaces;
        }
        // Motion blur: the mean of the scene at times spread evenly while the shutter is open (the middle of each
        // of samples equal parts of that time)
        const int samples = std::max( 1, std::min(_samples.lock()->getValueAtTime(args.time), 1024) );
        const double shutter = (samples > 1) ? std::max( 0., _shutter.lock()->getValueAtTime(args.time) ) : 0.;
        double open = 0.;
        switch ( _shutterOffset.lock()->getValueAtTime(args.time) ) {
        case 0:
            open = -shutter / 2.;
            break;
        case 2:
            open = -shutter;
            break;
        case 3:
            open = _shutterCustomOffset.lock()->getValueAtTime(args.time);
            break;
        default:
            break;
        }
        // The motion vectors (measured on Nuke 15.2, repro/nuke_lab/planes_lab2.py, planes_lab3.py): from the frame
        // to half of the shutter time later, whatever the shutter offset (a custom offset adds its half), in
        // pixels (distance) or divided by that time (velocity). Classic goes to half of the shutter time later
        // with the offset start, earlier with centred, the whole shutter time earlier with end.
        Geo3D::PreparedSceneConstPtr motionScene;
        if (outputs.motion) {
            const double shutterTime = std::max( 0., _shutter.lock()->getValueAtTime(args.time) );
            const int offsetType = _shutterOffset.lock()->getValueAtTime(args.time);
            double dt = (shutterTime + ( (offsetType == 3) ? _shutterCustomOffset.lock()->getValueAtTime(args.time) : 0. ) ) / 2.;
            if (motionType == 1) {
                outputs.motionType = Geo3D::eMotionVectorClassic;
                if (offsetType == 0) {
                    dt = -shutterTime / 2.;
                } else if (offsetType == 2) {
                    dt = -shutterTime;
                }
            } else if (motionType == 2) {
                outputs.motionScale = (dt != 0.) ? 1. / dt : 0.;
            }
            if (dt != 0.) {
                // the scene at that time, with the images of the frame; kept with the scene of the frame
                motionScene = getPreparedScene( args.time + dt, args.time, args.view, std::max( (std::size_t)2, (std::size_t)samples * 2 + 2 ) );
                if ( !motionScene || aborted() ) {
                    return eStatusFailed;
                }
                outputs.motionTo = motionScene.get();
            }
        }
        if ( (samples == 1) || (shutter == 0.) ) {
            Geo3D::PreparedSceneConstPtr scene = getPreparedScene(args.time, args.time, args.view, motionScene ? 2 : 1);
            if ( !scene || aborted() || !scene->render(roi, settings, &pixels[0], outputs, abortedCallback, this) ) {
                return eStatusFailed;
            }
        } else {
            if (hasVectors) {
                // the vectors are those of the scene at the frame, not blurred
                Geo3D::RenderOutputs vectors = outputs;
                vectors.depth = NULL;
                std::vector<float> scratch( pixels.size() );
                Geo3D::PreparedSceneConstPtr scene = getPreparedScene(args.time, args.time, args.view, (std::size_t)samples * 2 + 2);
                if ( !scene || aborted() || !scene->render(roi, settings, &scratch[0], vectors, abortedCallback, this) ) {
                    return eStatusFailed;
                }
            }
            std::vector<float> one( pixels.size() );
            std::vector<float> oneDepth( depth.size() );
            const float weight = 1.f / samples;
            Geo3D::PreparedSceneConstPtr drawn;
            for (int i = 0; i < samples; ++i) {
                const double time = args.time + open + shutter * (i + 0.5) / samples;
                Geo3D::PreparedSceneConstPtr scene = getPreparedScene(time, args.time, args.view, (std::size_t)samples * 2);
                if ( !scene || aborted() ) {
                    return eStatusFailed;
                }
                // where nothing moved since the last sample, its picture is this one's
                if ( !drawn || !scene->sameFaces(*drawn) ) {
                    if ( !scene->render(roi, settings, &one[0], depthPixels ? &oneDepth[0] : NULL, abortedCallback, this) ) {
                        return eStatusFailed;
                    }
                    drawn = scene;
                }
                for (std::size_t k = 0; k < pixels.size(); ++k) {
                    pixels[k] += one[k] * weight;
                }
                // the depth is the nearest of the samples
                for (std::size_t k = 0; k < depth.size(); ++k) {
                    depth[k] = std::max(depth[k], oneDepth[k]);
                }
            }
        }
        // The position or the normal instead of the colours of the scene (the normal if both are asked there):
        // as they are, not multiplied by the alpha; the background still shows where the scene lets it (as Nuke)
        if ( !normal.empty() && (normalChannel == 1) ) {
            for (std::size_t k = 0; k < nPixels; ++k) {
                std::copy(&normal[k * 3], &normal[k * 3] + 3, &pixels[k * 4]);
            }
        } else if ( !position.empty() && (positionChannel == 1) ) {
            for (std::size_t k = 0; k < nPixels; ++k) {
                std::copy(&position[k * 3], &position[k * 3] + 3, &pixels[k * 4]);
            }
        }
        // The background, under the scene
        ImagePtr bg;
        if ( getInput(0) ) {
            RectD bounds;
            bounds.x1 = roi.x1;
            bounds.y1 = roi.y1;
            bounds.x2 = roi.x2;
            bounds.y2 = roi.y2;
            RectI roiPixel;
            bg = getImage(0, args.time, args.mappedScale, args.view, &bounds, NULL, true /*mapToClipPrefs*/, true /*dontUpscale*/,
                          eStorageModeRAM, NULL, &roiPixel);
            if ( aborted() ) {
                return eStatusFailed;
            }
            if ( bg && ( (bg->getBitDepth() != eImageBitDepthFloat) || (bg->getMipmapLevel() != 0) ) ) {
                bg.reset();
            }
        }
        if (bg) {
            Image::ReadAccess bgAccess( bg.get() );
            const int bgComps = (int)bg->getComponentsCount();
            for (int y = roi.y1; y < roi.y2; ++y) {
                float* dst = &pixels[(std::size_t)(y - roi.y1) * width * 4];
                for (int x = roi.x1; x < roi.x2; ++x, dst += 4) {
                    const float keep = 1.f - dst[3];
                    if (keep <= 0.f) {
                        continue;
                    }
                    const float* src = (const float*)bgAccess.pixelAt(x, y);
                    if (!src) {
                        continue;
                    }
                    if (bgComps == 4) {
                        for (int c = 0; c < 4; ++c) {
                            dst[c] += src[c] * keep;
                        }
                    } else if (bgComps == 3) {
                        for (int c = 0; c < 3; ++c) {
                            dst[c] += src[c] * keep;
                        }
                        dst[3] += keep;
                    } else if (bgComps == 1) {
                        dst[3] += src[0] * keep;
                    }
                }
            }
        }
        for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator it = args.outputPlanes.begin(); it != args.outputPlanes.end(); ++it) {
            Image* image = it->second.get();
            if (!image) {
                continue;
            }
            const std::string planeID = it->first.getPlaneID();
            const bool isDepth = ( planeID == depthPlane().getPlaneID() );
            // a layer of vectors: its pixels and how many values each has
            const std::vector<float>* vectors = NULL;
            int nValues = 0;
            if ( !motion.empty() && ( planeID == motionPlane(motionChannel == 1).getPlaneID() ) ) {
                vectors = &motion;
                nValues = 2;
            } else if ( (positionChannel == 2) && !position.empty() && ( planeID == vectorPlane(false).getPlaneID() ) ) {
                vectors = &position;
                nValues = 3;
            } else if ( (normalChannel == 2) && !normal.empty() && ( planeID == vectorPlane(true).getPlaneID() ) ) {
                vectors = &normal;
                nValues = 3;
            }
            if ( !isDepth && !vectors && !it->first.isColorPlane() ) {
                image->fillZero(roi);
                continue;
            }
            if ( (image->getBitDepth() != eImageBitDepthFloat) || (image->getMipmapLevel() != 0) ) {
                setPersistentMessage( eMessageTypeError, tr("The 3D scene is drawn in float images at full resolution only.").toStdString() );

                return eStatusFailed;
            }
            const int nComps = (int)image->getComponentsCount();
            Image::WriteAccess access(image);
            for (int y = roi.y1; y < roi.y2; ++y) {
                float* dst = (float*)access.pixelAt(roi.x1, y);
                if (!dst) {
                    continue;
                }
                if (isDepth) {
                    const float* z = &depth[(std::size_t)(y - roi.y1) * width];
                    for (int x = roi.x1; x < roi.x2; ++x, dst += nComps, ++z) {
                        for (int c = 0; c < nComps; ++c) {
                            dst[c] = *z;
                        }
                    }
                    continue;
                }
                if (vectors) {
                    const float* v = &(*vectors)[(std::size_t)(y - roi.y1) * width * nValues];
                    for (int x = roi.x1; x < roi.x2; ++x, dst += nComps, v += nValues) {
                        for (int c = 0; c < nComps; ++c) {
                            dst[c] = (c < nValues) ? v[c] : 0.f;
                        }
                    }
                    continue;
                }
                const float* src = &pixels[(std::size_t)(y - roi.y1) * width * 4];
                for (int x = roi.x1; x < roi.x2; ++x, dst += nComps, src += 4) {
                    if (nComps == 1) {
                        dst[0] = src[3];
                    } else {
                        for (int c = 0; c < nComps; ++c) {
                            dst[c] = (c < 4) ? src[c] : 0.f;
                        }
                    }
                }
            }
        }
    } catch (const std::bad_alloc&) {
        setPersistentMessage( eMessageTypeError, tr("Not enough memory to draw the 3D scene.").toStdString() );

        return eStatusFailed;
    } catch (const std::exception& e) {
        setPersistentMessage( eMessageTypeError, e.what() );

        return eStatusFailed;
    }
    if ( hasPersistentMessage() ) {
        clearPersistentMessage(false);
    }

    return eStatusOK;
} // ScanlineRender::render

NATRON_NAMESPACE_EXIT
