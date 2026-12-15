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

#ifndef Engine_DeepImage_h
#define Engine_DeepImage_h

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

class DeepImage;
typedef std::shared_ptr<DeepImage> DeepImagePtr;
typedef std::shared_ptr<const DeepImage> DeepImageConstPtr;

/**
 * @brief A deep image: each pixel of a rectangle holds any number of samples, each with a depth range
 * (front, back) and one value per channel.
 *
 * Layout: the samples of all pixels are in one array, pixel after pixel (rows from the bottom, as everywhere in
 * Natron), and a sample is getStride() floats: front, back, then the channels in the order of getChannels().
 *
 * Conventions, which every producer keeps and every consumer relies on:
 * - the samples of a pixel are sorted by front, nearest first (then by back);
 * - the colour channels are premultiplied by the alpha of the sample (channel "A"), as in OpenEXR deep files;
 * - a pixel outside the bounds has no sample: getSampleCount() and getSamples() take any coordinate.
 *
 * An image is built in two steps: allocate() with the number of samples of each pixel, then the samples are
 * written in place (getMutableSamples()). After that it is never modified, so it is shared between threads and
 * nodes without a lock.
 **/
class DeepImage
{
public:

    /// Index of the depths in a sample; the channels follow.
    enum { eFront = 0, eBack = 1, eFirstChannel = 2 };

    /**
     * @brief An image without sample over bounds. channels are the names of the channels, in the order of the
     * values of a sample: "R", "G", "B", "A" for the colour, "layer.channel" for the others.
     **/
    DeepImage(const RectI& bounds,
              const std::vector<std::string>& channels);

    const RectI& getBounds() const { return _bounds; }

    const std::vector<std::string>& getChannels() const { return _channels; }

    int getChannelsCount() const { return (int)_channels.size(); }

    /// The number of floats of a sample: front, back and the channels
    int getStride() const { return eFirstChannel + (int)_channels.size(); }

    /// The index of a channel in getChannels(), -1 if the image does not have it. The value of the channel in
    /// a sample is at eFirstChannel + index.
    int getChannelIndex(const std::string& name) const;

    /// The index of the alpha channel ("A"), -1 if there is none: the samples are then opaque for the flattening
    int getAlphaIndex() const { return _alphaIndex; }

    /**
     * @brief Sets the number of samples of every pixel of the bounds (rows from the bottom, width() counts per
     * row) and allocates the samples, zeroed. Throws std::bad_alloc when the memory is not there.
     **/
    void allocate(const std::vector<unsigned int>& sampleCounts);

    std::size_t getSampleCount(int x,
                               int y) const
    {
        if ( !_bounds.contains(x, y) || _offsets.empty() ) {
            return 0;
        }
        const std::size_t i = pixelIndex(x, y);

        return _offsets[i + 1] - _offsets[i];
    }

    /// The samples of a pixel: getSampleCount(x, y) * getStride() floats. NULL if the pixel has no sample.
    const float* getSamples(int x,
                            int y,
                            std::size_t* count) const
    {
        *count = getSampleCount(x, y);

        return *count ? &_samples[_offsets[pixelIndex(x, y)] * getStride()] : NULL;
    }

    /// To fill the image after allocate(). (x, y) must be in the bounds.
    float* getMutableSamples(int x,
                             int y,
                             std::size_t* count)
    {
        return const_cast<float*>( getSamples(x, y, count) );
    }

    /// The number of samples of the whole image
    std::size_t getTotalSampleCount() const { return _offsets.empty() ? 0 : _offsets.back(); }

    /// The memory held by the image, in bytes
    std::size_t getMemorySize() const;

    /// Sorts the samples of every pixel by front then back, nearest first: to call after filling the image from a
    /// source that does not promise that order (a file).
    void sortSamples();

private:

    std::size_t pixelIndex(int x,
                           int y) const
    {
        return (std::size_t)(y - _bounds.y1) * (std::size_t)_bounds.width() + (std::size_t)(x - _bounds.x1);
    }

    RectI _bounds;
    std::vector<std::string> _channels;
    int _alphaIndex;
    std::vector<std::size_t> _offsets; // first sample of each pixel, and the total at the end; empty before allocate()
    std::vector<float> _samples;
};

/**
 * @brief What a deep merge does with the samples of its inputs.
 **/
enum DeepMergeOperationEnum
{
    /// All the samples of all the inputs
    eDeepMergeCombine = 0,
    /// The samples of the first input, each made darker by the samples of the other inputs that are in front of it
    eDeepMergeHoldout,
    /// All the samples of all the inputs; the ones that fill the same range of depth are added
    eDeepMergePlus
};

/**
 * @brief The settings of DeepOps::merge().
 *
 * Without legacy, the samples that have a thickness are first split at the depths where another sample starts or
 * ends, so that two samples either fill the same range of depth or do not overlap. Then:
 * - combine: the samples of the same range are merged into one (the alpha of both, each colour weighted by the
 *   density of its sample);
 * - plus: the samples of the same range are added, alpha included;
 * - holdout: a sample of the first input is multiplied by the transparency of the samples of the other inputs
 *   that start at its front depth or nearer. With volumetricHoldout the samples of the first input are kept as
 *   they are and the samples of the other inputs are added to the result in black, with their alpha (the result
 *   flattened is the holdout): only where both fill the same range is the sample of the first input multiplied
 *   by the transparency of the other, which is then left out.
 *
 * With legacy, no sample is merged and combine does not split any. In a holdout a sample without thickness is
 * multiplied by the transparency of the samples strictly nearer, and by a part of the transparency of the volume
 * it is in, in proportion to the depth gone through; a sample with a thickness is split at the depths of the
 * other inputs, and where it overlaps a volume both are taken as uniform densities.
 *
 * dropHidden (combine and plus): the samples that start behind the nearest opaque sample are left out.
 **/
struct DeepMergeOptions
{
    DeepMergeOperationEnum operation;
    bool legacy;
    bool dropHidden;
    bool volumetricHoldout;

    DeepMergeOptions()
        : operation(eDeepMergeCombine)
        , legacy(false)
        , dropHidden(false)
        , volumetricHoldout(false)
    {
    }
};

namespace DeepOps {
/**
 * @brief Composites the samples of a pixel, nearest first, each over the ones behind it:
 * out[c] = sum over the samples of value[c] * (1 - alpha of what is in front).
 * samples are count samples of stride floats, sorted (see DeepImage); channels are nOut channel indices as given by
 * DeepImage::getChannelIndex(), -1 for a channel that the image does not have (0 is written); alphaIndex is
 * DeepImage::getAlphaIndex(). out receives nOut values.
 * Overlapping samples are not split: a sample is taken as a whole at its front depth.
 **/
void flattenPixel(const float* samples,
                  std::size_t count,
                  int stride,
                  int alphaIndex,
                  const int* channels,
                  int nOut,
                  float* out);

/**
 * @brief True if a sample of the pixel starts before another one, nearer, ends: the samples overlap in depth, and
 * flattenPixel() and flattenPixelVolumetric() differ.
 **/
bool hasOverlap(const float* samples,
                std::size_t count,
                int stride);

/**
 * @brief Like flattenPixel(), with the samples that have a thickness (back > front) taken as volumes of uniform
 * density, as "Interpreting OpenEXR Deep Pixels" defines it: the samples that overlap are first split at the
 * depths where another sample starts or ends (a part of a sample has the alpha 1 - (1 - alpha)^(its share of
 * the thickness), and its colour in proportion), then the parts that fill the same range of depth are merged
 * into one sample, and the result is composited from the nearest to the farthest.
 * Without overlap the result is the one of flattenPixel(). scratch is a buffer reused between calls.
 **/
void flattenPixelVolumetric(const float* samples,
                            std::size_t count,
                            int stride,
                            int alphaIndex,
                            const int* channels,
                            int nOut,
                            float* out,
                            std::vector<float>& scratch);

/**
 * @brief The depth of a flattened pixel, as the reference compositor's DeepToImage gives it (measured on 30 stacks
 * of samples, repro/nuke_lab/deep_lab9.py): the samples are met from the nearest to the farthest until one is
 * opaque; those of alpha 0 are not counted. depth is the mean of the middles (front + back) / 2 of the samples
 * met, each weighted by its own alpha (not by what is seen of it): 0.5 at 2 before an opaque one at 8 gives 6.
 * front and back are the nearest front and the farthest back of the samples met.
 * With volumetric, the samples that overlap are first split where another one starts or ends, and the parts that
 * fill the same range are one sample (see flattenPixelVolumetric()); samples without thickness at the same depth
 * stay apart.
 * zInverse is 1 / depth, the value of the layer depth (0 when there is nothing or when the depth is 0); front and
 * back are infinite when there is nothing. scratch is a buffer reused between calls.
 **/
void flattenPixelDepth(const float* samples,
                       std::size_t count,
                       int stride,
                       int alphaIndex,
                       bool volumetric,
                       float* zInverse,
                       float* front,
                       float* back,
                       std::vector<float>& scratch);

/**
 * @brief Merges images over roi. The result has the channels of all the inputs (a sample of an input without a
 * channel has 0 for it), in the order they are met. Null inputs are skipped; with eDeepMergeHoldout the first
 * entry of inputs is the image that is held out, and must be there.
 **/
DeepImagePtr merge(const std::vector<DeepImageConstPtr>& inputs,
                   const RectI& roi,
                   const DeepMergeOptions& options);

/// merge() with the legacy behaviour (see DeepMergeOptions) and no other setting
DeepImagePtr merge(const std::vector<DeepImageConstPtr>& inputs,
                   const RectI& roi,
                   DeepMergeOperationEnum operation);
} // namespace DeepOps

NATRON_NAMESPACE_EXIT

#endif // Engine_DeepImage_h
