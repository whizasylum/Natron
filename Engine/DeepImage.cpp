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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "DeepImage.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <stdexcept>

NATRON_NAMESPACE_ENTER

DeepImage::DeepImage(const RectI& bounds,
                     const std::vector<std::string>& channels)
    : _bounds(bounds)
    , _channels(channels)
    , _alphaIndex(-1)
    , _offsets()
    , _samples()
{
    _alphaIndex = getChannelIndex("A");
}

int
DeepImage::getChannelIndex(const std::string& name) const
{
    for (std::size_t i = 0; i < _channels.size(); ++i) {
        if (_channels[i] == name) {
            return (int)i;
        }
    }

    return -1;
}

void
DeepImage::allocate(const std::vector<unsigned int>& sampleCounts)
{
    const std::size_t nPixels = _bounds.isNull() ? 0 : (std::size_t)_bounds.width() * (std::size_t)_bounds.height();

    if (sampleCounts.size() != nPixels) {
        throw std::invalid_argument("DeepImage::allocate: one sample count per pixel is expected");
    }
    _offsets.resize(nPixels + 1);
    std::size_t total = 0;
    for (std::size_t i = 0; i < nPixels; ++i) {
        _offsets[i] = total;
        total += sampleCounts[i];
    }
    _offsets[nPixels] = total;
    _samples.assign(total * getStride(), 0.f);
}

std::size_t
DeepImage::getMemorySize() const
{
    return sizeof(*this) + _offsets.capacity() * sizeof(std::size_t) + _samples.capacity() * sizeof(float);
}

namespace {
/// Orders sample indices of a pixel by front, then back
struct SampleOrder
{
    const float* samples;
    int stride;

    bool operator()(unsigned int a,
                    unsigned int b) const
    {
        const float* sa = samples + (std::size_t)a * stride;
        const float* sb = samples + (std::size_t)b * stride;

        if (sa[DeepImage::eFront] != sb[DeepImage::eFront]) {
            return sa[DeepImage::eFront] < sb[DeepImage::eFront];
        }

        return sa[DeepImage::eBack] < sb[DeepImage::eBack];
    }
};

bool
isSorted(const float* samples,
         std::size_t count,
         int stride)
{
    for (std::size_t i = 1; i < count; ++i) {
        const float* prev = samples + (i - 1) * stride;
        const float* cur = prev + stride;
        if ( (cur[DeepImage::eFront] < prev[DeepImage::eFront]) ||
             ( (cur[DeepImage::eFront] == prev[DeepImage::eFront]) && (cur[DeepImage::eBack] < prev[DeepImage::eBack]) ) ) {
            return false;
        }
    }

    return true;
}
} // namespace

void
DeepImage::sortSamples()
{
    const int stride = getStride();
    std::vector<unsigned int> order;
    std::vector<float> sorted;

    for (std::size_t p = 0; p + 1 < _offsets.size(); ++p) {
        const std::size_t count = _offsets[p + 1] - _offsets[p];
        float* samples = count ? &_samples[_offsets[p] * stride] : NULL;
        if ( (count < 2) || isSorted(samples, count, stride) ) {
            continue;
        }
        order.resize(count);
        for (std::size_t i = 0; i < count; ++i) {
            order[i] = (unsigned int)i;
        }
        SampleOrder cmp = { samples, stride };
        // stable: samples at the same depth keep the order of the file
        std::stable_sort(order.begin(), order.end(), cmp);
        sorted.resize(count * stride);
        for (std::size_t i = 0; i < count; ++i) {
            std::memcpy( &sorted[i * stride], samples + (std::size_t)order[i] * stride, stride * sizeof(float) );
        }
        std::memcpy( samples, &sorted[0], count * stride * sizeof(float) );
    }
}

void
DeepOps::flattenPixel(const float* samples,
                      std::size_t count,
                      int stride,
                      int alphaIndex,
                      const int* channels,
                      int nOut,
                      float* out)
{
    for (int c = 0; c < nOut; ++c) {
        out[c] = 0.f;
    }
    float transparency = 1.f; // of everything in front of the current sample
    for (std::size_t i = 0; i < count && transparency > 0.f; ++i, samples += stride) {
        for (int c = 0; c < nOut; ++c) {
            if (channels[c] >= 0) {
                out[c] += samples[DeepImage::eFirstChannel + channels[c]] * transparency;
            }
        }
        const float alpha = (alphaIndex >= 0) ? samples[DeepImage::eFirstChannel + alphaIndex] : 1.f;
        transparency *= (1.f - alpha);
    }
}

namespace {
/// The samples of one input for the pixel being merged, and where each of its channels goes in the output
struct MergeSource
{
    const DeepImage* image;
    std::vector<int> channelMap; // index in the output channels of each channel of the image
    const float* samples;
    std::size_t count;
    std::size_t next; // first sample not yet copied
};
}

DeepImagePtr
DeepOps::merge(const std::vector<DeepImageConstPtr>& inputs,
               const RectI& roi,
               DeepMergeOperationEnum operation)
{
    if ( (operation == eDeepMergeHoldout) && ( inputs.empty() || !inputs[0] ) ) {
        throw std::invalid_argument("DeepOps::merge: nothing to hold out");
    }

    // With a holdout the result is the first input, with its channels; the others only give their alpha.
    std::vector<std::string> channels;
    std::vector<MergeSource> sources;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        if (!inputs[i]) {
            continue;
        }
        MergeSource s;
        s.image = inputs[i].get();
        s.samples = NULL;
        s.count = s.next = 0;
        const std::vector<std::string>& inChannels = s.image->getChannels();
        s.channelMap.resize( inChannels.size() );
        for (std::size_t c = 0; c < inChannels.size(); ++c) {
            std::vector<std::string>::iterator found = std::find(channels.begin(), channels.end(), inChannels[c]);
            if ( found != channels.end() ) {
                s.channelMap[c] = (int)( found - channels.begin() );
            } else if ( (operation == eDeepMergeHoldout) && (i > 0) ) {
                s.channelMap[c] = -1;
            } else {
                s.channelMap[c] = (int)channels.size();
                channels.push_back(inChannels[c]);
            }
        }
        sources.push_back(s);
    }

    DeepImagePtr ret = std::make_shared<DeepImage>(roi, channels);
    const std::size_t nSources = (operation == eDeepMergeHoldout) ? 1 : sources.size();
    std::vector<unsigned int> counts;
    if ( !roi.isNull() ) {
        counts.reserve( (std::size_t)roi.width() * roi.height() );
        for (int y = roi.y1; y < roi.y2; ++y) {
            for (int x = roi.x1; x < roi.x2; ++x) {
                std::size_t n = 0;
                for (std::size_t s = 0; s < nSources; ++s) {
                    n += sources[s].image->getSampleCount(x, y);
                }
                counts.push_back( (unsigned int)n );
            }
        }
    }
    ret->allocate(counts);
    if ( roi.isNull() || sources.empty() ) {
        return ret;
    }

    const int outStride = ret->getStride();
    for (int y = roi.y1; y < roi.y2; ++y) {
        for (int x = roi.x1; x < roi.x2; ++x) {
            std::size_t outCount;
            float* out = ret->getMutableSamples(x, y, &outCount);
            if (!outCount) {
                continue;
            }
            for (std::size_t s = 0; s < sources.size(); ++s) {
                sources[s].samples = sources[s].image->getSamples(x, y, &sources[s].count);
                sources[s].next = 0;
            }

            if (operation == eDeepMergeHoldout) {
                // The samples of the first input, each multiplied by the transparency of the samples of the other
                // inputs that are strictly in front of it. Each input is sorted: one pass over all of them.
                MergeSource& main = sources[0];
                std::vector<float> transparency(sources.size(), 1.f);
                for (std::size_t i = 0; i < main.count; ++i, out += outStride) {
                    const float* in = main.samples + i * main.image->getStride();
                    float held = 1.f;
                    for (std::size_t s = 1; s < sources.size(); ++s) {
                        MergeSource& h = sources[s];
                        const int hStride = h.image->getStride();
                        const int hAlpha = h.image->getAlphaIndex();
                        while ( (h.next < h.count) && (h.samples[h.next * hStride + DeepImage::eFront] < in[DeepImage::eFront]) ) {
                            const float a = (hAlpha >= 0) ? h.samples[h.next * hStride + DeepImage::eFirstChannel + hAlpha] : 1.f;
                            transparency[s] *= (1.f - a);
                            ++h.next;
                        }
                        held *= transparency[s];
                    }
                    out[DeepImage::eFront] = in[DeepImage::eFront];
                    out[DeepImage::eBack] = in[DeepImage::eBack];
                    for (std::size_t c = 0; c < main.channelMap.size(); ++c) {
                        out[DeepImage::eFirstChannel + main.channelMap[c]] = in[DeepImage::eFirstChannel + c] * held;
                    }
                }
                continue;
            }

            // Combine: the sorted lists of the inputs are merged into one sorted list. At the same depth the
            // sample of the first input comes first.
            for (std::size_t i = 0; i < outCount; ++i, out += outStride) {
                MergeSource* best = NULL;
                const float* bestSample = NULL;
                for (std::size_t s = 0; s < sources.size(); ++s) {
                    MergeSource& src = sources[s];
                    if (src.next >= src.count) {
                        continue;
                    }
                    const float* sample = src.samples + src.next * src.image->getStride();
                    if ( !best || (sample[DeepImage::eFront] < bestSample[DeepImage::eFront]) ||
                         ( (sample[DeepImage::eFront] == bestSample[DeepImage::eFront]) &&
                           (sample[DeepImage::eBack] < bestSample[DeepImage::eBack]) ) ) {
                        best = &src;
                        bestSample = sample;
                    }
                }
                assert(best);
                out[DeepImage::eFront] = bestSample[DeepImage::eFront];
                out[DeepImage::eBack] = bestSample[DeepImage::eBack];
                for (std::size_t c = 0; c < best->channelMap.size(); ++c) {
                    out[DeepImage::eFirstChannel + best->channelMap[c]] = bestSample[DeepImage::eFirstChannel + c];
                }
                ++best->next;
            }
        }
    }

    return ret;
} // DeepOps::merge

NATRON_NAMESPACE_EXIT
