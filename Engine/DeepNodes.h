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

#ifndef Engine_DeepNodes_h
#define Engine_DeepNodes_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <string>

#include "Engine/DeepEffect.h"

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

#define PLUGINID_NATRON_DEEPREAD    (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepRead")
#define PLUGINID_NATRON_DEEPTOIMAGE (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepToImage")
#define PLUGINID_NATRON_DEEPMERGE   (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepMerge")
#define PLUGINID_NATRON_DEEPFROMIMAGE (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepFromImage")

#define kDeepReadParamFilename "filename"
#define kDeepReadParamFirstFrame "firstFrame"
#define kDeepReadParamLastFrame "lastFrame"
#define kDeepMergeParamOperation "operation"
#define kDeepMergeParamDropHidden "dropHidden"
#define kDeepMergeParamVolumetricHoldout "volumetricHoldout"
#define kDeepMergeParamLegacy "legacy"
#define kDeepToImageParamVolumetric "volumetricComposition"
#define PLUGINID_NATRON_DEEPCONSTANT (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepConstant")
#define PLUGINID_NATRON_DEEPCROP (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepCrop")
#define PLUGINID_NATRON_DEEPRECOLOR (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepRecolor")
#define kDeepRecolorParamTargetInputAlpha "targetInputAlpha"
#define PLUGINID_NATRON_DEEPTRANSFORM (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepTransform")
#define kDeepTransformParamTranslate "translate"
#define kDeepTransformParamZScale "zScale"
#define PLUGINID_NATRON_DEEPWRITE (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepWrite")
#define kDeepWriteParamFilename "filename"
#define kDeepWriteParamFirstFrame "firstFrame"
#define kDeepWriteParamLastFrame "lastFrame"
#define kDeepWriteParamWrite "writeFiles"
#define kDeepConstantParamColor "color"
#define kDeepConstantParamFront "front"
#define kDeepConstantParamBack "back"
#define kDeepConstantParamSamples "nsamples"
#define kDeepCropParamUseZNear "useZNear"
#define kDeepCropParamZNear "zNear"
#define kDeepCropParamUseZFar "useZFar"
#define kDeepCropParamZFar "zFar"
#define kDeepCropParamKeepOutsideZ "keepOutsideZRange"
#define kDeepCropParamUseBBox "useBBox"
#define kDeepCropParamBBoxBottomLeft "bboxBottomLeft"
#define kDeepCropParamBBoxTopRight "bboxTopRight"
#define kDeepCropParamKeepOutsideBBox "keepOutsideBBox"
#define kDeepFromImageParamSetZ "setZ"
#define kDeepFromImageParamZ "z"
#define kDeepFromImageParamPremult "premult"
#define kDeepFromImageParamKeepZeroAlpha "keepZeroAlpha"
#define PLUGINID_NATRON_DEEPHOLDOUT (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepHoldout")
#define kDeepHoldoutParamOccluded "computeOccludedSamples"
#define PLUGINID_NATRON_DEEPCOLORCORRECT (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepColorCorrect")
#define kDeepColorCorrectParamMix "mix"
#define kDeepColorCorrectParamLimitZ "limitZ"
#define kDeepColorCorrectParamZMapIn "zmapIn"
#define kDeepColorCorrectParamZMapOut "zmapOut"
#define kDeepColorCorrectParamDeoverlap "deoverlap"
#define kDeepColorCorrectParamLegacy "legacy"
/// The inputs of DeepMerge: B, A, A2 ... (Nuke's node takes any number)
#define kDeepMergeMaxInputs 10
#define PLUGINID_NATRON_DEEPREFORMAT (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepReformat")
#define PLUGINID_NATRON_DEEPEXPRESSION (NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB ".built-in.DeepExpression")

/**
 * @brief Flattens deep data to an image. Every deep effect does it for its own image (DeepEffect::render()):
 * this node is the place in the graph where the deep part of a script ends.
 **/
class DeepToImage
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepToImage(n);
    }

    DeepToImage(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPTOIMAGE;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepToImage";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Deep";
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;
    virtual bool isFlattenVolumetric(double time) const OVERRIDE FINAL;
    virtual bool isDeepOutputCached() const OVERRIDE FINAL
    {
        return false;
    }

    /// The layers: rgba, depth (Z) and deep (front, back)
    virtual bool hasDepthPlanes() const OVERRIDE FINAL
    {
        return true;
    }

    virtual bool isMultiPlanar() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual ComponentsNeededStatusEnum getComponentsNeededAndProduced(double time, ViewIdx view,
                                                                      EffectInstance::ComponentsNeededMap* comps,
                                                                      double* passThroughTime,
                                                                      int* passThroughView,
                                                                      int* passThroughInput) OVERRIDE FINAL WARN_UNUSED_RETURN;

    KnobBoolWPtr _volumetric;
};

/**
 * @brief Merges the samples of its inputs (see DeepMergeOperationEnum).
 **/
class DeepMerge
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepMerge(n);
    }

    DeepMerge(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPMERGE;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepMerge";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return kDeepMergeMaxInputs;
    }

    virtual bool isInputOptional(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return inputNb != 0;
    }

    virtual std::string getInputLabel(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        if (inputNb == 0) {
            return "B";
        }

        return inputNb == 1 ? std::string("A") : "A" + std::to_string(inputNb);
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    KnobChoiceWPtr _operation;
    KnobBoolWPtr _dropHidden;
    KnobBoolWPtr _volumetricHoldout;
    KnobBoolWPtr _legacy;
};

/**
 * @brief Makes deep data from an image: one sample per pixel that is not transparent black, at the depth of the
 * depth layer of the image (layer "depth", channel Z) or at a depth given by a parameter.
 **/
class DeepFromImage
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepFromImage(n);
    }

    DeepFromImage(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPFROMIMAGE;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepFromImage";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Source";
    }

    virtual bool isDeepInput(int /*inputNb*/) const OVERRIDE FINAL
    {
        return false;
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    KnobBoolWPtr _setZ, _premult, _keepZeroAlpha;
    KnobDoubleWPtr _z;
};

/**
 * @brief The samples of the first input that are left once the samples of the second one are put in front of
 * them: flattened, the part of the first input in the picture of both.
 **/
class DeepHoldout
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepHoldout(n);
    }

    DeepHoldout(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPHOLDOUT;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepHoldout";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 2;
    }

    virtual bool isInputOptional(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return inputNb != 0;
    }

    virtual std::string getInputLabel(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return inputNb == 0 ? "Main" : "Holdout";
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    KnobBoolWPtr _occluded;
};

/**
 * @brief Colour correction of the samples: saturation, contrast, gamma, gain and offset, for the whole range of
 * values and for the shadows, the midtones and the highlights.
 **/
class DeepColorCorrect
    : public DeepEffect
{
public:

    enum { eMaster = 0, eShadows, eMidtones, eHighlights, eGroupCount };
    enum { eSaturation = 0, eContrast, eGamma, eGain, eOffset, eControlCount };

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepColorCorrect(n);
    }

    DeepColorCorrect(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPCOLORCORRECT;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepColorCorrect";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Deep";
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    KnobColorWPtr _controls[eGroupCount][eControlCount];
    KnobBoolWPtr _process[4];
    KnobDoubleWPtr _mix, _zmapIn, _zmapOut;
    KnobBoolWPtr _limitZ, _deoverlap, _legacy;
};

/**
 * @brief Deep data that is the same in every pixel of the project format: a colour between two depths, in one
 * sample or cut in several slices that together have that colour.
 **/
class DeepConstant
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepConstant(n);
    }

    DeepConstant(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPCONSTANT;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepConstant";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 0;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool isGenerator() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual StatusEnum getRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD* rod) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual StatusEnum getPreferredMetadata(NodeMetadata& metadata) OVERRIDE FINAL;

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    KnobColorWPtr _color;
    KnobDoubleWPtr _front, _back;
    KnobIntWPtr _samples;
};

/**
 * @brief Removes the samples outside a range of depth and outside a rectangle (or inside them).
 **/
class DeepCrop
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepCrop(n);
    }

    DeepCrop(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPCROP;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepCrop";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Deep";
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    KnobBoolWPtr _useZNear, _useZFar, _keepOutsideZ, _useBBox, _keepOutsideBBox;
    KnobDoubleWPtr _zNear, _zFar, _bboxBottomLeft, _bboxTopRight;
};

/**
 * @brief Gives the samples of deep data the colour of an image: in each pixel the colour of the image is shared
 * between the samples so that, flattened, they give that colour.
 **/
class DeepRecolor
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepRecolor(n);
    }

    DeepRecolor(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPRECOLOR;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepRecolor";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 2;
    }

    virtual bool isInputOptional(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return inputNb != 0;
    }

    virtual std::string getInputLabel(int inputNb) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return inputNb == 0 ? "Depth" : "Color";
    }

    virtual bool isDeepInput(int inputNb) const OVERRIDE FINAL
    {
        return inputNb == 0;
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    KnobBoolWPtr _targetInputAlpha;
};

/**
 * @brief Moves the samples: in the image by a whole number of pixels, and in depth (depth * scale + translation).
 **/
class DeepTransform
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepTransform(n);
    }

    DeepTransform(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPTRANSFORM;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepTransform";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Deep";
    }

    virtual StatusEnum getRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD* rod) OVERRIDE FINAL WARN_UNUSED_RETURN;

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    /// The translation in the image at a time, in whole pixels
    void getPixelTranslation(double time, int* tx, int* ty) const;

    KnobDoubleWPtr _translate, _zScale;
};

/**
 * @brief Writes the deep data of its input to deep OpenEXR files, when its button is pressed (or triggered by a
 * script). It is not a writer of the render engine: the frames are written one after the other on the thread
 * that presses the button. The node passes its input on.
 **/
class DeepWrite
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepWrite(n);
    }

    DeepWrite(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPWRITE;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepWrite";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Deep";
    }

    /// Writes the file of a frame. Throws std::runtime_error (or an exception of OpenEXR) when it cannot.
    void writeFrame(int frame);

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual bool knobChanged(KnobI* k,
                             ValueChangedReasonEnum reason,
                             ViewSpec view,
                             double time,
                             bool originatedFromMainThread) OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;
    virtual bool isDeepOutputCached() const OVERRIDE FINAL
    {
        return false;
    }

    KnobOutputFileWPtr _filename;
    KnobIntWPtr _firstFrame, _lastFrame;
    KnobButtonWPtr _write;
};

struct DeepReadPrivate;

/**
 * @brief An expression for each colour channel and each depth of the samples.
 **/
class DeepExpression
    : public DeepEffect
{
public:
    enum { eTempCount = 4, eTargetCount = 6 };

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepExpression(n);
    }

    DeepExpression(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPEXPRESSION;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepExpression";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Deep";
    }

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;
    KnobStringWPtr _tempNames[eTempCount], _tempExprs[eTempCount];
    KnobStringWPtr _exprs[eTargetCount]; // r, g, b, a, front, back
};

/**
 * @brief Changes the size of deep data: the pixels are moved whole, the samples are not filtered.
 **/
class DeepReformat
    : public DeepEffect
{
public:
    /// One axis of the output: where each pixel of an axis of the input goes
    struct Axis
    {
        bool fromY; // the axis of the input that this axis of the output shows
        double step, offset; // position of the input pixel j: step * j + offset
    };

    struct Geometry
    {
        Axis x, y;
        RectI inFormat, outFormat;
        bool blackOutside, preserveBBox;
    };

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepReformat(n);
    }

    DeepReformat(NodePtr n)
        : DeepEffect(n)
    {
    }

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPREFORMAT;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepReformat";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 1;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual std::string getInputLabel(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "Deep";
    }

    virtual StatusEnum getRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD* rod) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual StatusEnum getPreferredMetadata(NodeMetadata& metadata) OVERRIDE FINAL;

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;
    void getGeometry(double time, Geometry* geometry) const;
    KnobChoiceWPtr _type, _resize;
    KnobIntWPtr _boxWidth, _boxHeight;
    KnobDoubleWPtr _scale;
    KnobBoolWPtr _boxFixed, _center, _flip, _flop, _turn, _blackOutside, _preserveBBox;
};

/**
 * @brief Reads deep data from OpenEXR files (deep scan lines or deep tiles), one file per frame.
 **/
class DeepRead
    : public DeepEffect
{
public:

    static EffectInstance* BuildEffect(NodePtr n)
    {
        return new DeepRead(n);
    }

    DeepRead(NodePtr n);

    virtual ~DeepRead();

    virtual std::string getPluginID() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return PLUGINID_NATRON_DEEPREAD;
    }

    virtual std::string getPluginLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return "DeepRead";
    }

    virtual std::string getPluginDescription() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getNInputs() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return 0;
    }

    virtual bool isInputOptional(int /*inputNb*/) const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return false;
    }

    virtual bool isGenerator() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return true;
    }

    virtual StatusEnum getRegionOfDefinition(U64 hash, double time, const RenderScale & scale, ViewIdx view, RectD* rod) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void getFrameRange(double *first, double *last) OVERRIDE FINAL;
    virtual StatusEnum getPreferredMetadata(NodeMetadata& metadata) OVERRIDE FINAL;
    virtual void purgeCaches() OVERRIDE FINAL;

private:

    virtual void initializeKnobs() OVERRIDE FINAL;
    virtual bool knobChanged(KnobI* k,
                             ValueChangedReasonEnum reason,
                             ViewSpec view,
                             double time,
                             bool originatedFromMainThread) OVERRIDE FINAL;
    virtual DeepImageConstPtr renderDeep(const DeepRenderArgs& args) OVERRIDE FINAL;

    /// The file of a frame: the frames before the first and after the last are the first and the last
    std::string getFileNameAtTime(double time, ViewIdx view) const;

    std::unique_ptr<DeepReadPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_DeepNodes_h
