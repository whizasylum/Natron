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
#include <cmath>
#include <cstring>
#include <limits>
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

bool
DeepOps::hasOverlap(const float* samples,
                    std::size_t count,
                    int stride)
{
    if (count < 2) {
        return false;
    }
    float farthest = samples[DeepImage::eBack];
    for (std::size_t i = 1; i < count; ++i) {
        const float* s = samples + i * stride;
        if (s[DeepImage::eFront] < farthest) {
            return true;
        }
        farthest = std::max(farthest, s[DeepImage::eBack]);
    }

    return false;
}

namespace {
/// Orders samples in a buffer by front then back
struct BufferSampleOrder
{
    const float* samples;
    int stride;

    bool operator()(std::size_t a,
                    std::size_t b) const
    {
        const float* sa = samples + a * stride;
        const float* sb = samples + b * stride;

        if (sa[DeepImage::eFront] != sb[DeepImage::eFront]) {
            return sa[DeepImage::eFront] < sb[DeepImage::eFront];
        }

        return sa[DeepImage::eBack] < sb[DeepImage::eBack];
    }
};

/**
 * @brief Merges sample b into sample a, which fills the same range of depth ("Interpreting OpenEXR Deep Pixels",
 * merging overlapping samples): the alpha is the one of both volumes together, and each colour is weighted by the
 * density of its volume.
 **/
void
mergeSameDepth(float* a,
               const float* b,
               int nChannels,
               int alphaIndex)
{
    const double a1 = (alphaIndex >= 0) ? std::max( 0., std::min( 1., (double)a[DeepImage::eFirstChannel + alphaIndex] ) ) : 1.;
    const double a2 = (alphaIndex >= 0) ? std::max( 0., std::min( 1., (double)b[DeepImage::eFirstChannel + alphaIndex] ) ) : 1.;
    const double am = 1. - (1. - a1) * (1. - a2);
    const double big = std::numeric_limits<float>::max();
    double w1, w2; // what each colour is multiplied by

    if ( (a1 == 1.) && (a2 == 1.) ) {
        w1 = w2 = 0.5;
    } else if (a1 == 1.) {
        w1 = 1.;
        w2 = 0.;
    } else if (a2 == 1.) {
        w1 = 0.;
        w2 = 1.;
    } else {
        const double u1 = -std::log1p(-a1);
        const double v1 = (u1 < a1 * big) ? u1 / a1 : 1.;
        const double u2 = -std::log1p(-a2);
        const double v2 = (u2 < a2 * big) ? u2 / a2 : 1.;
        const double u = u1 + u2;
        const double w = ( (u > 1.) || (am < u * big) ) ? am / u : 1.;
        w1 = v1 * w;
        w2 = v2 * w;
    }
    for (int c = 0; c < nChannels; ++c) {
        if (c == alphaIndex) {
            a[DeepImage::eFirstChannel + c] = (float)am;
        } else {
            a[DeepImage::eFirstChannel + c] = (float)(a[DeepImage::eFirstChannel + c] * w1 + b[DeepImage::eFirstChannel + c] * w2);
        }
    }
}
} // namespace

void
DeepOps::flattenPixelVolumetric(const float* samples,
                                std::size_t count,
                                int stride,
                                int alphaIndex,
                                const int* channels,
                                int nOut,
                                float* out,
                                std::vector<float>& scratch)
{
    if ( !hasOverlap(samples, count, stride) ) {
        flattenPixel(samples, count, stride, alphaIndex, channels, nOut, out);

        return;
    }
    const int nChannels = stride - DeepImage::eFirstChannel;

    // 1. the depths where a sample starts or ends
    std::vector<float> depths;
    depths.reserve(count * 2);
    for (std::size_t i = 0; i < count; ++i) {
        depths.push_back(samples[i * stride + DeepImage::eFront]);
        depths.push_back(samples[i * stride + DeepImage::eBack]);
    }
    std::sort( depths.begin(), depths.end() );
    depths.erase( std::unique( depths.begin(), depths.end() ), depths.end() );

    // 2. each sample split at the depths inside it
    scratch.clear();
    for (std::size_t i = 0; i < count; ++i) {
        const float* s = samples + i * stride;
        const float front = s[DeepImage::eFront];
        const float back = s[DeepImage::eBack];
        std::vector<float>::const_iterator first = std::upper_bound(depths.begin(), depths.end(), front);
        if ( !(back > front) || (first == depths.end() ) || (*first >= back) ) {
            // without thickness, or nothing starts or ends inside it
            scratch.insert(scratch.end(), s, s + stride);
            continue;
        }
        const double alpha = (alphaIndex >= 0) ? std::max( 0., std::min( 1., (double)s[DeepImage::eFirstChannel + alphaIndex] ) ) : 1.;
        float partFront = front;
        for (std::vector<float>::const_iterator it = first;; ++it) {
            const float partBack = ( ( it == depths.end() ) || (*it >= back) ) ? back : *it;
            const double share = ( (double)partBack - partFront ) / ( (double)back - front );
            // the alpha of the part, and what the colours are multiplied by
            double partAlpha, scale;
            if (alpha >= 1.) {
                partAlpha = 1.;
                scale = 1.;
            } else if (alpha <= 0.) {
                partAlpha = 0.;
                scale = share;
            } else {
                partAlpha = -std::expm1( share * std::log1p(-alpha) );
                scale = partAlpha / alpha;
            }
            const std::size_t at = scratch.size();
            scratch.resize(at + stride);
            float* part = &scratch[at];
            part[DeepImage::eFront] = partFront;
            part[DeepImage::eBack] = partBack;
            for (int c = 0; c < nChannels; ++c) {
                part[DeepImage::eFirstChannel + c] = (c == alphaIndex) ? (float)partAlpha : (float)(s[DeepImage::eFirstChannel + c] * scale);
            }
            if (partBack >= back) {
                break;
            }
            partFront = partBack;
        }
    }

    // 3. sorted, and the parts that fill the same range of depth merged into one
    const std::size_t nParts = scratch.size() / stride;
    std::vector<std::size_t> order(nParts);
    for (std::size_t i = 0; i < nParts; ++i) {
        order[i] = i;
    }
    BufferSampleOrder cmp = { &scratch[0], stride };
    std::stable_sort(order.begin(), order.end(), cmp);
    std::vector<float> tidy;
    tidy.reserve( scratch.size() );
    for (std::size_t i = 0; i < nParts; ++i) {
        const float* part = &scratch[order[i] * stride];
        const std::size_t n = tidy.size();
        if ( (n >= (std::size_t)stride) && (part[DeepImage::eBack] > part[DeepImage::eFront]) &&
             (tidy[n - stride + DeepImage::eFront] == part[DeepImage::eFront]) &&
             (tidy[n - stride + DeepImage::eBack] == part[DeepImage::eBack]) ) {
            mergeSameDepth(&tidy[n - stride], part, nChannels, alphaIndex);
        } else {
            tidy.insert(tidy.end(), part, part + stride);
        }
    }
    flattenPixel(&tidy[0], tidy.size() / stride, stride, alphaIndex, channels, nOut, out);
} // DeepOps::flattenPixelVolumetric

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
