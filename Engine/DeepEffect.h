/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

#ifndef Engine_DeepEffect_h
#define Engine_DeepEffect_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>

#include "Engine/DeepImage.h"
#include "Engine/EffectInstance.h"
#include "Engine/ViewIdx.h"

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief What is asked to a deep effect: the samples of the pixels of roi (pixel coordinates at scale 1) at a
 * time and for a view.
 **/
struct DeepRenderArgs
{
    double time;
    ViewIdx view;
    RectI roi;

    /// The effect whose render asks for the deep data, down the graph: the work stops when its render is aborted.
    const EffectInstance* requester;

    DeepRenderArgs()
        : time(0.)
        , view(0)
        , roi()
        , requester(NULL)
    {
    }
};

/**
 * @brief The base class of the nodes that produce deep data (see DeepImage).
 *
 * A deep effect is also an image effect: its image is its deep data flattened (render()). The viewer, the
 * region of definition, the frame range, the hash and the image cache therefore work as for any node, and
 * a deep node can be viewed without a DeepToImage.
 *
 * The deep data does not go through the image pipeline (EffectInstance::renderRoI(), the image cache): an effect
 * asks its inputs for it with getDeepInput(), which goes up the graph through the nodes that pass their input on
 * unchanged (Dot, Teleport, the inputs and output of a Group, Switch, a disabled node) to the first deep effect,
 * and calls its getDeepImage(). The results are kept in a cache of their own, shared by all the deep effects and
 * limited in memory.
 *
 * renderDeep() only reads its parameters at the time and view it is given: it runs on the thread of the render
 * that asks for the data, which is the render of another node.
 **/
class DeepEffect
    : public EffectInstance
{
public:

    DeepEffect(NodePtr n);

    virtual ~DeepEffect();

    /**
     * @brief The deep data of this effect over args.roi, from the cache or rendered. The image may have other
     * bounds than args.roi: it has all the samples of the pixels of args.roi.
     * Returns a null pointer when the render of args.requester is aborted. Throws std::runtime_error, with a
     * message for the user, when the data cannot be made (e.g. a file that is missing).
     **/
    DeepImageConstPtr getDeepImage(const DeepRenderArgs& args);

    /// Empties the cache of deep data of all the effects
    static void clearDeepCache();

    /// The memory that the cache of deep data may hold, in bytes
    static void setDeepCacheMaximumSize(std::size_t bytes);
    static std::size_t getDeepCacheSize();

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
        grouping->push_back(PLUGIN_GROUP_DEEP);
    }

    virtual void addAcceptedComponents(int inputNb, std::list<ImagePlaneDesc>* comps) OVERRIDE;
    virtual void addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const OVERRIDE;

    /// renderDeep() may run on several threads at once, and the image is not split in tiles by the host: the
    /// deep data is asked band after band by render().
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

    /// The images of the deep inputs are not needed: their deep data is asked in render(). Only the inputs that
    /// are images (isDeepInput() false) are.
    virtual FramesNeededMap getFramesNeeded(double time, ViewIdx view) OVERRIDE WARN_UNUSED_RETURN;

    /// False for an input that takes an image (see getImageInput()), not deep data
    virtual bool isDeepInput(int /*inputNb*/) const
    {
        return true;
    }
    virtual void purgeCaches() OVERRIDE;

protected:

    /**
     * @brief The deep data of the effect over args.roi, see getDeepImage(). Called on any thread, possibly on
     * several at once: the parameters are read at args.time and args.view. May return the image of an input as
     * it is, or a null pointer when args.requester is aborted, and may throw std::runtime_error.
     **/
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) = 0;

    /**
     * @brief The deep data of an input over args.roi. Returns a null pointer when the input is not connected, or
     * when the render is aborted (see isAborted()). Throws std::runtime_error when what is connected does not
     * produce deep data.
     **/
    DeepImageConstPtr getDeepInput(int inputNb, const DeepRenderArgs& args);

    /**
     * @brief The image of an input that is not deep (isDeepInput() false), as float pixels over args.roi, for the
     * effects that make deep data from an image. plane is the layer wanted, the colour (RGBA) if null.
     * Returns a null pointer when the input is not connected, has no such layer, or the render is aborted. The
     * image may not cover all of args.roi: the pixels outside its bounds are transparent black.
     **/
    ImagePtr getImageInput(int inputNb, const DeepRenderArgs& args, const ImagePlaneDesc* plane = NULL);

    static bool isAborted(const DeepRenderArgs& args)
    {
        return args.requester && args.requester->aborted();
    }

    /// True for an effect whose image also has the layers depthPlane() and frontBackPlane(), made by
    /// DeepOps::flattenPixelDepth(): the effect must then be multi-planar and say that it produces them.
    virtual bool hasDepthPlanes() const
    {
        return false;
    }

    /// The layer depth, as an EXR file names it: one channel, Z = 1 / the depth
    static const ImagePlaneDesc& depthPlane();

    /// The layer deep: front and back, the nearest and the farthest depths of what is seen
    static const ImagePlaneDesc& frontBackPlane();

    /// False to flatten each sample whole at its front depth, without splitting the samples that overlap in depth
    /// (see DeepOps::flattenPixelVolumetric()). Read at each render.
    virtual bool isFlattenVolumetric(double /*time*/) const
    {
        return true;
    }

    /// False for an effect that returns the image of its input unchanged: no need to keep it twice in the cache.
    virtual bool isDeepOutputCached() const
    {
        return true;
    }

    /// Flattens the deep data of the effect (see the class). The deep effects do not override it.
    virtual StatusEnum render(const RenderActionArgs& args) OVERRIDE WARN_UNUSED_RETURN;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_DeepEffect_h
