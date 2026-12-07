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

#ifndef Engine_GeoNodes_h
#define Engine_GeoNodes_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>
#include <vector>

#include <QtCore/QMutex>

#include "Engine/EffectInstance.h"
#include "Engine/Geo3D.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

#define GEO_PLUGINID(name) (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in." name)
#define PLUGINID_NATRON_AXIS GEO_PLUGINID("Axis")
#define PLUGINID_NATRON_CAMERA GEO_PLUGINID("Camera")
#define PLUGINID_NATRON_CARD GEO_PLUGINID("Card")
#define PLUGINID_NATRON_SPHERE GEO_PLUGINID("Sphere")
#define PLUGINID_NATRON_CUBE GEO_PLUGINID("Cube")
#define PLUGINID_NATRON_CYLINDER GEO_PLUGINID("Cylinder")
#define PLUGINID_NATRON_READGEO GEO_PLUGINID("ReadGeo")
#define PLUGINID_NATRON_TRANSFORMGEO GEO_PLUGINID("TransformGeo")
#define PLUGINID_NATRON_SCENE GEO_PLUGINID("Scene")
#define PLUGINID_NATRON_PROJECT3D GEO_PLUGINID("Project3D")
#define PLUGINID_NATRON_MERGEMAT GEO_PLUGINID("MergeMat")
#define PLUGINID_NATRON_SCANLINERENDER GEO_PLUGINID("ScanlineRender")

NATRON_NAMESPACE_ENTER

/// When and for whom something of the 3D system is asked
struct GeoArgs
{
    double time;
    ViewIdx view;

    /// The effect whose render asks, down the graph: the work stops when its render is aborted.
    const EffectInstance* requester;

    /// With hasImageTime, the images of the objects are those of imageTime whatever the time: the samples of a
    /// motion blur move the objects and the cameras, and share the images of the frame.
    double imageTime;
    bool hasImageTime;

    GeoArgs()
        : time(0.), view(0), requester(NULL), imageTime(0.), hasImageTime(false)
    {
    }
};

/**
 * @brief The base class of the nodes of the 3D system that do not make an image: axes, cameras, objects,
 * materials. What they make (a matrix, a camera, a scene, a material: see Engine/Geo3D.h) does not go through the
 * image pipeline: the node that needs it asks the node connected to its input, through the nodes that pass
 * their input on unchanged (Dot, Teleport, the inputs and output of a Group, Switch, a disabled node), with
 * upstream(). Only ScanlineRender makes an image of it.
 *
 * These nodes are image effects all the same, so that the graph, the hash and the project work as for any
 * node: their image is transparent black, of the format of the project.
 *
 * The functions that give the 3D data only read the parameters at the time and view they are given: they run on
 * the thread of the render that asks, which is the render of another node.
 **/
class Geo3DEffect
    : public EffectInstance
{
public:

    Geo3DEffect(NodePtr n);

    virtual ~Geo3DEffect();

    /**
     * @brief The effect that feeds an input of effect, once the nodes that pass their input on unchanged are
     * skipped; null if nothing is connected. *time and *view are updated when such a node changes them.
     **/
    static EffectInstancePtr upstream(const EffectInstance* effect, int inputNb, double* time, ViewIdx* view);

    virtual int getMajorVersion() const OVERRIDE WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual int getMinorVersion() const OVERRIDE WARN_UNUSED_RETURN
    {
        return 0;
    }

    virtual void getPluginGrouping(std::list<std::string>* grouping) const OVERRIDE
    {
        grouping->push_back(PLUGIN_GROUP_3D);
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual void addAcceptedComponents(int inputNb, std::list<ImagePlaneDesc>* comps) OVERRIDE;
    virtual void addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const OVERRIDE;
    virtual RenderSafetyEnum renderThreadSafety() const OVERRIDE WARN_UNUSED_RETURN
    {
        return eRenderSafetyFullySafe;
    }

    virtual bool supportsTiles() const OVERRIDE WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual bool supportsMultiResolution() const OVERRIDE WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual bool getCreateChannelSelectorKnob() const OVERRIDE WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool isHostChannelSelectorSupported(bool* defaultR, bool* defaultG, bool* defaultB, bool* defaultA) const OVERRIDE WARN_UNUSED_RETURN;

    /// No image of the inputs is needed to make the (empty) image of the node
    virtual FramesNeededMap getFramesNeeded(double time, ViewIdx view) OVERRIDE WARN_UNUSED_RETURN;
    virtual StatusEnum getRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD* rod) OVERRIDE WARN_UNUSED_RETURN;
    virtual StatusEnum getPreferredMetadata(NodeMetadata& metadata) OVERRIDE;

protected:

    static bool isAborted(const GeoArgs& args)
    {
        return args.requester && args.requester->aborted();
    }

    /// The translate, rotate, scale... parameters that axes, cameras and objects share
    struct TransformKnobs
    {
        KnobChoiceWPtr order, rotationOrder;
        KnobDoubleWPtr translate, rotate, scaling, uniformScale, skew, pivot, pivotRotate;
        KnobBoolWPtr useMatrix;
        KnobDoubleWPtr matrix[4][4]; // [row][column]: one parameter each, so that scripts can set them

        void create(Geo3DEffect* effect, const KnobPagePtr& page);
        Geo3D::Mat4 getMatrix(double time) const;
    };

    /// The parameter of the nodes that have a look input: the axis that is turned towards what is connected to it
    struct LookKnobs
    {
        KnobChoiceWPtr axis;

        void create(Geo3DEffect* effect, const KnobPagePtr& page, int defaultAxis);
    };

    /**
     * @brief world, turned towards the axis connected to the look input inputNb (see Geo3D::lookAt); world itself
     * if nothing is connected. Throws std::runtime_error if what is connected is not an axis.
     **/
    Geo3D::Mat4 applyLook(int inputNb, const LookKnobs& knobs, const GeoArgs& args, const Geo3D::Mat4& world) const;

    /**
     * @brief The matrix of the axis connected to an input (an Axis or a Camera, with its own parents), the
     * identity if nothing is connected. Throws std::runtime_error if what is connected is not an axis.
     **/
    Geo3D::Mat4 getAxisInput(int inputNb, const GeoArgs& args) const;

    /**
     * @brief The image of an input as a texture: all of it, at full resolution. Null if nothing is connected or
     * the render is aborted.
     **/
    Geo3D::TextureConstPtr getTextureInput(int inputNb, const GeoArgs& args, bool blackOutside = false);

    /**
     * @brief What colours a surface, from an input: the material of a material node (Project3D, MergeMat), else
     * the image of the input as a texture. Null if nothing is connected or the render is aborted.
     **/
    Geo3D::MaterialConstPtr getMaterialInput(int inputNb, const GeoArgs& args, bool blackOutside = false);

    /// The format of the image of an input (the format of the project if nothing is connected)
    RectI getInputFormat(int inputNb, double* pixelAspectRatio = NULL) const;

    /// The (empty) image of the node
    virtual StatusEnum render(const RenderActionArgs& args) OVERRIDE WARN_UNUSED_RETURN;

public:

    virtual void purgeCaches() OVERRIDE;

private:

    // The last image copied for the samples of a motion blur (see GeoArgs::imageTime), which all use it
    struct TextureEntry
    {
        U64 hash;
        double time;
        int view;
        int inputNb;
        bool blackOutside;
        Geo3D::TextureConstPtr texture;
    };

    QMutex _textureMutex;
    std::list<TextureEntry> _textures;
};

// The declarations that every node class repeats
#define GEO_NODE(Class, Base, pluginID, label) \
public: \
    static EffectInstance* BuildEffect(NodePtr n) { return new Class(n); } \
    Class(NodePtr n) : Base(n) {} \
    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN { return pluginID; } \
    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN { return label; } \
    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN; \
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN; \
    virtual std::string getInputLabel(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN; \
private: \
    virtual void initializeKnobs() OVERRIDE FINAL;

/// A place in the scene: something that is connected to it moves with it. Its input is another axis, its parent.
class AxisEffect
    : public Geo3DEffect
{
public:

    AxisEffect(NodePtr n)
        : Geo3DEffect(n)
    {
    }

    /// The place of the axis in the scene: its own transform in the space of its parent
    Geo3D::Mat4 getWorldMatrix(const GeoArgs& args) const;

protected:

    /// defaultLookAxis: a Geo3D::LookAxisEnum
    void createAxisKnobs(const KnobPagePtr& page, int defaultLookAxis);

    TransformKnobs _transform;
    LookKnobs _look;
};

class Axis
    : public AxisEffect
{
    GEO_NODE(Axis, AxisEffect, PLUGINID_NATRON_AXIS, "Axis")
};

/// A camera: an axis with a lens. Input: an axis, its parent.
class Camera
    : public AxisEffect
{
    GEO_NODE(Camera, AxisEffect, PLUGINID_NATRON_CAMERA, "Camera")

public:

    Geo3D::Camera getCamera(const GeoArgs& args) const;

private:

    KnobChoiceWPtr _projection;
    KnobDoubleWPtr _focal, _hAperture, _vAperture, _near, _far, _winTranslate, _winScale, _winRoll;
};

/// The base class of the nodes that make or change a scene
class GeoEffect
    : public Geo3DEffect
{
public:

    GeoEffect(NodePtr n)
        : Geo3DEffect(n)
    {
    }

    /**
     * @brief The scene that the node makes at a time. Null when the render of args.requester is aborted. Throws
     * std::runtime_error, with a message for the user, when the scene cannot be made.
     **/
    virtual Geo3D::SceneConstPtr getScene(const GeoArgs& args) = 0;

protected:

    /// The scene of the node connected to an input; null if nothing is connected or the render is aborted.
    /// Throws std::runtime_error if what is connected does not make a scene.
    Geo3D::SceneConstPtr getSceneInput(int inputNb, const GeoArgs& args) const;
};

/// The base class of the objects made of one mesh: Card, Sphere, Cube, Cylinder. Input: the image put on it.
class PrimitiveEffect
    : public GeoEffect
{
public:

    PrimitiveEffect(NodePtr n)
        : GeoEffect(n)
    {
    }

    virtual Geo3D::SceneConstPtr getScene(const GeoArgs& args) OVERRIDE FINAL;

protected:

    /// The mesh at a time, and a transform that is applied to it before the transform of the parameters
    virtual Geo3D::MeshConstPtr makeMesh(const GeoArgs& args, Geo3D::Mat4* local) = 0;

    /// Whether the image of the object is transparent black past its edges, instead of its edge pixels repeated
    virtual bool isImageBlackOutside(double /*time*/) const
    {
        return false;
    }

    void createPrimitiveKnobs(const KnobPagePtr& page, int rows, int columns);

    KnobIntWPtr _rows, _columns;
    TransformKnobs _transform;
};

class Card
    : public PrimitiveEffect
{
    GEO_NODE(Card, PrimitiveEffect, PLUGINID_NATRON_CARD, "Card")
    virtual Geo3D::MeshConstPtr makeMesh(const GeoArgs& args, Geo3D::Mat4* local) OVERRIDE FINAL;
    virtual bool isImageBlackOutside(double time) const OVERRIDE FINAL;

    KnobChoiceWPtr _orientation;
    KnobBoolWPtr _imageAspect, _blackOutside;
    KnobDoubleWPtr _z, _lensFocal, _lensHAperture;
};

class Sphere
    : public PrimitiveEffect
{
    GEO_NODE(Sphere, PrimitiveEffect, PLUGINID_NATRON_SPHERE, "Sphere")
    virtual Geo3D::MeshConstPtr makeMesh(const GeoArgs& args, Geo3D::Mat4* local) OVERRIDE FINAL;

    KnobDoubleWPtr _radius, _uExtent, _vExtent;
};

class Cube
    : public PrimitiveEffect
{
    GEO_NODE(Cube, PrimitiveEffect, PLUGINID_NATRON_CUBE, "Cube")
    virtual Geo3D::MeshConstPtr makeMesh(const GeoArgs& args, Geo3D::Mat4* local) OVERRIDE FINAL;

    KnobDoubleWPtr _cube;
};

class Cylinder
    : public PrimitiveEffect
{
    GEO_NODE(Cylinder, PrimitiveEffect, PLUGINID_NATRON_CYLINDER, "Cylinder")
    virtual Geo3D::MeshConstPtr makeMesh(const GeoArgs& args, Geo3D::Mat4* local) OVERRIDE FINAL;

    KnobDoubleWPtr _radius, _height, _uExtent;
    KnobBoolWPtr _closeTop, _closeBottom;
};

/// An object read from a file (Wavefront .obj). Input: the image put on it, where its texture coordinates say.
class ReadGeo
    : public PrimitiveEffect
{
    GEO_NODE(ReadGeo, PrimitiveEffect, PLUGINID_NATRON_READGEO, "ReadGeo")
    virtual Geo3D::MeshConstPtr makeMesh(const GeoArgs& args, Geo3D::Mat4* local) OVERRIDE FINAL;

    KnobFileWPtr _file;
    // the file read last: read again if its name, its size or its date changes
    QMutex _meshMutex;
    std::string _meshPath;
    qint64 _meshSize, _meshDate;
    Geo3D::MeshConstPtr _mesh;
};

/// Moves the scene of its first input. Second input: an axis, the parent of the transform. Third: what it looks at.
class TransformGeo
    : public GeoEffect
{
    GEO_NODE(TransformGeo, GeoEffect, PLUGINID_NATRON_TRANSFORMGEO, "TransformGeo")

public:

    virtual Geo3D::SceneConstPtr getScene(const GeoArgs& args) OVERRIDE FINAL;

private:

    TransformKnobs _transform;
    LookKnobs _look;
};

/// The scenes of all its inputs together
class SceneNode
    : public GeoEffect
{
    GEO_NODE(SceneNode, GeoEffect, PLUGINID_NATRON_SCENE, "Scene")

public:

    virtual Geo3D::SceneConstPtr getScene(const GeoArgs& args) OVERRIDE FINAL;
};

/// The base class of the nodes that are connected to the image input of an object to colour it another way
class MaterialEffect
    : public Geo3DEffect
{
public:

    MaterialEffect(NodePtr n)
        : Geo3DEffect(n)
    {
    }

    /// Null when the render of args.requester is aborted; throws std::runtime_error with a message for the user
    virtual Geo3D::MaterialConstPtr getMaterial(const GeoArgs& args) = 0;
};

/// Projects an image on the objects through a camera. Inputs: the image, the camera.
class Project3D
    : public MaterialEffect
{
    GEO_NODE(Project3D, MaterialEffect, PLUGINID_NATRON_PROJECT3D, "Project3D")

public:

    virtual Geo3D::MaterialConstPtr getMaterial(const GeoArgs& args) OVERRIDE FINAL;

private:

    KnobChoiceWPtr _projectOn;
    KnobBoolWPtr _crop;
};

/// Merges two materials. Inputs: B, A.
class MergeMat
    : public MaterialEffect
{
    GEO_NODE(MergeMat, MaterialEffect, PLUGINID_NATRON_MERGEMAT, "MergeMat")

public:

    virtual Geo3D::MaterialConstPtr getMaterial(const GeoArgs& args) OVERRIDE FINAL;

private:

    KnobChoiceWPtr _operation;
};

/**
 * @brief The image of a scene seen by a camera. Inputs: the background (it gives the format of the image, and
 * the scene is drawn over it), the scene, the camera.
 **/
class ScanlineRender
    : public EffectInstance
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new ScanlineRender(n);
    }

    ScanlineRender(NodePtr n);

    virtual ~ScanlineRender();

    virtual int getMajorVersion() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual int getMinorVersion() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 0;
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_SCANLINERENDER;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "ScanlineRender";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void getPluginGrouping(std::list<std::string>* grouping) const OVERRIDE FINAL
    {
        grouping->push_back(PLUGIN_GROUP_3D);
    }

    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 3;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual std::string getInputLabel(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void addAcceptedComponents(int inputNb, std::list<ImagePlaneDesc>* comps) OVERRIDE FINAL;
    virtual void addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const OVERRIDE FINAL;

    /// The image is drawn region by region, each on its own thread
    virtual RenderSafetyEnum renderThreadSafety() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return eRenderSafetyFullySafeFrame;
    }

    virtual bool supportsTiles() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual bool supportsMultiResolution() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual bool getCreateChannelSelectorKnob() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool isHostChannelSelectorSupported(bool* defaultR, bool* defaultG, bool* defaultB, bool* defaultA) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual FramesNeededMap getFramesNeeded(double time, ViewIdx view) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual StatusEnum getRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD* rod) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual StatusEnum getPreferredMetadata(NodeMetadata& metadata) OVERRIDE FINAL;
    virtual void purgeCaches() OVERRIDE FINAL;

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual StatusEnum render(const RenderActionArgs& args) OVERRIDE FINAL WARN_UNUSED_RETURN;

    /// The format of the image: that of the background, or of the project
    Format getFormat() const;

    /// The scene seen by the camera at a time, with the images of imageTime, made once for all the regions and
    /// threads of a frame. keep: how many scenes are kept at least (the samples of a motion blur).
    Geo3D::PreparedSceneConstPtr getPreparedScene(double time, double imageTime, ViewIdx view, std::size_t keep);

    struct PreparedEntry
    {
        U64 hash;
        double time, imageTime;
        int view;
        Geo3D::PreparedSceneConstPtr scene;
    };

    QMutex _preparedMutex;
    std::list<PreparedEntry> _prepared; // the most recent first

    KnobChoiceWPtr _filter, _projection, _shutterOffset;
    KnobChoiceWPtr _motionVectorsType, _motionChannel, _positionChannel, _normalChannel;
    KnobBoolWPtr _outputShaderVectors;
    /// The layers: rgba, depth (Z, 1 / the distance of the nearest surface) and, if they are asked for, forward or
    /// backward (u, v: the motion), P and N (x, y, z: the position and the normal); the others are those of bg
    virtual bool isMultiPlanar() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual ComponentsNeededStatusEnum getComponentsNeededAndProduced(double time, ViewIdx view,
                                                                      EffectInstance::ComponentsNeededMap* comps,
                                                                      double* passThroughTime,
                                                                      int* passThroughView,
                                                                      int* passThroughInput) OVERRIDE FINAL WARN_UNUSED_RETURN;
    KnobBoolWPtr _transparency, _filterAlongRows;
    KnobChoiceWPtr _antialiasing;
    KnobIntWPtr _overscan, _samples;
    KnobDoubleWPtr _shutter, _shutterCustomOffset;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_GeoNodes_h
