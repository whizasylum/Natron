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
        const float alpha = (alphaIndex >= 0) ? samples[DeepImage::eFirstChannel + alphaIndex] : 1.f;
        if (alpha == 0.f) {
            // as the reference: a sample without alpha gives nothing, whatever its colour
            continue;
        }
        for (int c = 0; c < nOut; ++c) {
            if (channels[c] >= 0) {
                out[c] += samples[DeepImage::eFirstChannel + channels[c]] * transparency;
            }
        }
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

namespace {
struct DepthSum
{
    double alpha, depth, front, back;

    DepthSum()
        : alpha(0.)
        , depth(0.)
        , front( std::numeric_limits<double>::infinity() )
        , back( -std::numeric_limits<double>::infinity() )
    {
    }

    void add(double a,
             double f,
             double b)
    {
        alpha += a;
        depth += a * (f + b) / 2.;
        front = std::min(front, f);
        back = std::max(back, b);
    }
};
}

void
DeepOps::flattenPixelDepth(const float* samples,
                           std::size_t count,
                           int stride,
                           int alphaIndex,
                           bool volumetric,
                           float* zInverse,
                           float* front,
                           float* back,
                           std::vector<float>& scratch)
{
    DepthSum sum;

    if ( !volumetric || !hasOverlap(samples, count, stride) ) {
        const float* s = samples;
        for (std::size_t i = 0; i < count; ++i, s += stride) {
            const double a = (alphaIndex >= 0) ? s[DeepImage::eFirstChannel + alphaIndex] : 1.;
            if ( !(a > 0.) ) {
                continue;
            }
            sum.add(std::min(a, 1.), s[DeepImage::eFront], s[DeepImage::eBack]);
            if (a >= 1.) {
                break;
            }
        }
    } else {
        // the depths where a sample starts or ends
        scratch.clear();
        const float* s = samples;
        for (std::size_t i = 0; i < count; ++i, s += stride) {
            scratch.push_back(s[DeepImage::eFront]);
            scratch.push_back(s[DeepImage::eBack]);
        }
        std::sort( scratch.begin(), scratch.end() );
        scratch.erase( std::unique( scratch.begin(), scratch.end() ), scratch.end() );
        bool opaque = false;
        for (std::size_t k = 0; k < scratch.size() && !opaque; ++k) {
            const double z0 = scratch[k];
            // the samples without thickness that are there, each one alone
            s = samples;
            for (std::size_t i = 0; i < count && !opaque; ++i, s += stride) {
                if ( (s[DeepImage::eFront] != z0) || (s[DeepImage::eBack] != z0) ) {
                    continue;
                }
                const double a = (alphaIndex >= 0) ? s[DeepImage::eFirstChannel + alphaIndex] : 1.;
                if (a > 0.) {
                    sum.add(std::min(a, 1.), z0, z0);
                    opaque = (a >= 1.);
                }
            }
            if ( opaque || ( k + 1 == scratch.size() ) ) {
                break;
            }
            // the parts of the volumes between this depth and the next one, as one sample
            const double z1 = scratch[k + 1];
            double through = 1.;
            s = samples;
            for (std::size_t i = 0; i < count; ++i, s += stride) {
                const double f = s[DeepImage::eFront], b = s[DeepImage::eBack];
                if ( !(f < b) || (f > z0) || (b < z1) ) {
                    continue;
                }
                const double a = (alphaIndex >= 0) ? s[DeepImage::eFirstChannel + alphaIndex] : 1.;
                if ( !(a > 0.) ) {
                    continue;
                }
                if (a >= 1.) {
                    through = 0.;
                } else {
                    const double share = (z1 - z0) / (b - f);
                    // (1 - a)^share; the whole sample if its thickness is not a number to divide by
                    through *= (share == share) ? std::exp(std::log1p(-a) * share) : (1. - a);
                }
            }
            if (through < 1.) {
                sum.add(1. - through, z0, z1);
                opaque = (through <= 0.);
            }
        }
    }
    const float inf = std::numeric_limits<float>::infinity();
    if ( !(sum.alpha > 0.) ) {
        *zInverse = 0.f;
        *front = *back = inf;

        return;
    }
    const double depth = sum.depth / sum.alpha;
    *zInverse = ( (depth != 0.) && (depth == depth) ) ? (float)(1. / depth) : 0.f;
    *front = (float)sum.front;
    *back = (float)sum.back;
} // DeepOps::flattenPixelDepth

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
        if ( (alphaIndex >= 0) && (s[DeepImage::eFirstChannel + alphaIndex] == 0.f) ) {
            // gives nothing (see flattenPixel())
            continue;
        }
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
/// An input of a merge, and where each of its channels goes in the output (-1: nowhere)
struct MergeSource
{
    const DeepImage* image;
    std::vector<int> channelMap;
};

double
clampedAlpha(const float* sample,
             int alphaIndex)
{
    return (alphaIndex >= 0) ? std::max( 0., std::min( 1., (double)sample[DeepImage::eFirstChannel + alphaIndex] ) ) : 1.;
}

/**
 * @brief Appends to dst the sample s (stride floats), split at the values of depths (sorted, without repeat) that
 * are strictly inside it: a part has the alpha 1 - (1 - alpha)^(its share of the thickness) and its other
 * channels in proportion.
 **/
void
appendSplit(const float* s,
            int stride,
            int alphaIndex,
            const std::vector<float>& depths,
            std::vector<float>& dst)
{
    const float front = s[DeepImage::eFront];
    const float back = s[DeepImage::eBack];
    std::vector<float>::const_iterator first = std::upper_bound(depths.begin(), depths.end(), front);

    if ( !(back > front) || ( first == depths.end() ) || (*first >= back) ) {
        dst.insert(dst.end(), s, s + stride);

        return;
    }
    const int nChannels = stride - DeepImage::eFirstChannel;
    const double alpha = clampedAlpha(s, alphaIndex);
    float partFront = front;
    for (std::vector<float>::const_iterator it = first;; ++it) {
        const float partBack = ( ( it == depths.end() ) || (*it >= back) ) ? back : *it;
        const double share = ( (double)partBack - partFront ) / ( (double)back - front );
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
        const std::size_t at = dst.size();
        dst.resize(at + stride);
        float* part = &dst[at];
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

/// Sorts samples (stride floats each) by front then back; the samples that compare equal keep their order
void
sortBuffer(std::vector<float>& samples,
           int stride,
           std::vector<float>& tmp,
           std::vector<std::size_t>& order)
{
    const std::size_t n = samples.size() / stride;

    if (n < 2) {
        return;
    }
    order.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        order[i] = i;
    }
    BufferSampleOrder cmp = { &samples[0], stride };
    std::stable_sort(order.begin(), order.end(), cmp);
    tmp.resize( samples.size() );
    for (std::size_t i = 0; i < n; ++i) {
        std::copy( samples.begin() + order[i] * stride, samples.begin() + (order[i] + 1) * stride, tmp.begin() + i * stride );
    }
    samples.swap(tmp);
}

void
addDepths(const std::vector<float>& samples,
          int stride,
          std::vector<float>& depths)
{
    for (std::size_t i = 0; i < samples.size(); i += stride) {
        depths.push_back(samples[i + DeepImage::eFront]);
        depths.push_back(samples[i + DeepImage::eBack]);
    }
}

void
splitBuffer(std::vector<float>& samples,
            int stride,
            int alphaIndex,
            const std::vector<float>& depths,
            std::vector<float>& tmp)
{
    tmp.clear();
    for (std::size_t i = 0; i < samples.size(); i += stride) {
        appendSplit(&samples[i], stride, alphaIndex, depths, tmp);
    }
    samples.swap(tmp);
}

/// Stride and alpha index of the samples of the inputs that hold out: front, back, alpha
enum { eHolderStride = 3, eHolderAlphaIndex = 0 };

/**
 * @brief The legacy holdout: what the part [front, back] of a sample of alpha partAlpha, already split at the
 * depths of the holders, is multiplied by.
 **/
double
legacyHeldRatio(float front,
                float back,
                double partAlpha,
                const std::vector<float>& holders)
{
    const bool isVolume = back > front;
    double before = 1.; // the transparency of what is in front of the part
    double density = 0.; // of the volumes that the part is in, over its thickness

    for (std::size_t i = 0; i < holders.size(); i += eHolderStride) {
        const float hFront = holders[i + DeepImage::eFront];
        const float hBack = holders[i + DeepImage::eBack];
        const double a = clampedAlpha(&holders[i], eHolderAlphaIndex);
        if ( !(hBack > hFront) ) {
            // a surface: in front of a volume that starts there, not of a surface at the same depth
            if ( isVolume ? (hFront <= front) : (hFront < front) ) {
                before *= (1. - a);
            }
        } else if (hBack <= front) {
            before *= (1. - a);
        } else if (hFront < (isVolume ? back : front) ) {
            // the part is in this volume
            if (a >= 1.) {
                return 0.;
            }
            const double u = -std::log1p(-a);
            const double thickness = (double)hBack - hFront;
            before *= std::exp(-u * ( (double)front - hFront ) / thickness);
            if (isVolume) {
                density += u * ( (double)back - front ) / thickness;
            }
        }
    }
    if ( (density <= 0.) || (partAlpha >= 1.) ) {
        return before;
    }
    if (partAlpha <= 0.) {
        return before * -std::expm1(-density) / density;
    }
    // two uniform densities in the same range: the share of the first one in what both absorb
    const double own = -std::log1p(-partAlpha);
    const double total = own + density;

    return before * (own / total) * -std::expm1(-total) / partAlpha;
}
} // namespace

DeepImagePtr
DeepOps::merge(const std::vector<DeepImageConstPtr>& inputs,
               const RectI& roi,
               DeepMergeOperationEnum operation)
{
    DeepMergeOptions options;

    options.operation = operation;
    options.legacy = true;

    return merge(inputs, roi, options);
}

DeepImagePtr
DeepOps::merge(const std::vector<DeepImageConstPtr>& inputs,
               const RectI& roi,
               const DeepMergeOptions& options)
{
    const bool holdout = (options.operation == eDeepMergeHoldout);
    const bool plus = (options.operation == eDeepMergePlus);
    // plus is nothing without the split of the samples
    const bool legacy = options.legacy && !plus;

    if ( holdout && ( inputs.empty() || !inputs[0] ) ) {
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
        const std::vector<std::string>& inChannels = s.image->getChannels();
        s.channelMap.resize( inChannels.size() );
        for (std::size_t c = 0; c < inChannels.size(); ++c) {
            std::vector<std::string>::iterator found = std::find(channels.begin(), channels.end(), inChannels[c]);
            if ( found != channels.end() ) {
                s.channelMap[c] = (int)( found - channels.begin() );
            } else if ( holdout && (i > 0) ) {
                s.channelMap[c] = -1;
            } else {
                s.channelMap[c] = (int)channels.size();
                channels.push_back(inChannels[c]);
            }
        }
        sources.push_back(s);
    }

    DeepImagePtr ret = std::make_shared<DeepImage>(roi, channels);
    std::vector<unsigned int> counts;
    if ( roi.isNull() ) {
        ret->allocate(counts);

        return ret;
    }
    counts.reserve( (std::size_t)roi.width() * roi.height() );

    const int stride = ret->getStride();
    const int nChannels = stride - DeepImage::eFirstChannel;
    const int alphaIndex = ret->getAlphaIndex();
    std::vector<float> all; // the samples of the result, pixel after pixel
    std::vector<float> samples, holders, depths, tmp, black;
    std::vector<std::size_t> order;
    std::vector<char> used;

    for (int y = roi.y1; y < roi.y2; ++y) {
        for (int x = roi.x1; x < roi.x2; ++x) {
            // the samples of the pixel with the channels of the result; the ones that hold out apart
            samples.clear();
            holders.clear();
            for (std::size_t s = 0; s < sources.size(); ++s) {
                const MergeSource& src = sources[s];
                std::size_t n;
                const float* in = src.image->getSamples(x, y, &n);
                const int inStride = src.image->getStride();
                if ( holdout && (s > 0) ) {
                    const int inAlpha = src.image->getAlphaIndex();
                    for (std::size_t i = 0; i < n; ++i, in += inStride) {
                        holders.push_back(in[DeepImage::eFront]);
                        holders.push_back(in[DeepImage::eBack]);
                        holders.push_back( (float)clampedAlpha(in, inAlpha) );
                    }
                    continue;
                }
                for (std::size_t i = 0; i < n; ++i, in += inStride) {
                    const std::size_t at = samples.size();
                    samples.resize(at + stride, 0.f);
                    samples[at + DeepImage::eFront] = in[DeepImage::eFront];
                    samples[at + DeepImage::eBack] = in[DeepImage::eBack];
                    for (std::size_t c = 0; c < src.channelMap.size(); ++c) {
                        if (src.channelMap[c] >= 0) {
                            samples[at + DeepImage::eFirstChannel + src.channelMap[c]] = in[DeepImage::eFirstChannel + c];
                        }
                    }
                }
            }
            const std::size_t pixelStart = all.size();
            if ( samples.empty() ) {
                counts.push_back(0);
                continue;
            }

            if (!holdout) {
                if (!legacy) {
                    depths.clear();
                    addDepths(samples, stride, depths);
                    std::sort( depths.begin(), depths.end() );
                    depths.erase( std::unique( depths.begin(), depths.end() ), depths.end() );
                    splitBuffer(samples, stride, alphaIndex, depths, tmp);
                }
                // at the same depth the sample of the first input comes first
                sortBuffer(samples, stride, tmp, order);
                for (std::size_t i = 0; i < samples.size(); i += stride) {
                    const float* in = &samples[i];
                    const std::size_t n = all.size();
                    if ( !legacy && (n > pixelStart) && (all[n - stride + DeepImage::eFront] == in[DeepImage::eFront]) &&
                         (all[n - stride + DeepImage::eBack] == in[DeepImage::eBack]) ) {
                        if (plus) {
                            for (int c = 0; c < nChannels; ++c) {
                                all[n - stride + DeepImage::eFirstChannel + c] += in[DeepImage::eFirstChannel + c];
                            }
                        } else {
                            mergeSameDepth(&all[n - stride], in, nChannels, alphaIndex);
                        }
                    } else {
                        all.insert(all.end(), in, in + stride);
                    }
                }
                if (options.dropHidden) {
                    // sorted by front: everything that starts behind the first opaque sample goes
                    for (std::size_t i = pixelStart; i < all.size(); i += stride) {
                        if (clampedAlpha(&all[i], alphaIndex) >= 1.) {
                            const float opaqueDepth = all[i + DeepImage::eFront];
                            std::size_t end = i + stride;
                            while ( ( end < all.size() ) && (all[end + DeepImage::eFront] <= opaqueDepth) ) {
                                end += stride;
                            }
                            all.resize(end);
                            break;
                        }
                    }
                }
            } else if (legacy) {
                depths.clear();
                addDepths(holders, eHolderStride, depths);
                std::sort( depths.begin(), depths.end() );
                depths.erase( std::unique( depths.begin(), depths.end() ), depths.end() );
                splitBuffer(samples, stride, alphaIndex, depths, tmp);
                sortBuffer(samples, stride, tmp, order);
                for (std::size_t i = 0; i < samples.size(); i += stride) {
                    const float* in = &samples[i];
                    const double ratio = legacyHeldRatio(in[DeepImage::eFront], in[DeepImage::eBack], clampedAlpha(in, alphaIndex), holders);
                    if ( (ratio <= 0.) && !holders.empty() ) {
                        continue;
                    }
                    const std::size_t at = all.size();
                    all.insert(all.end(), in, in + stride);
                    for (int c = 0; c < nChannels; ++c) {
                        all[at + DeepImage::eFirstChannel + c] = (float)(in[DeepImage::eFirstChannel + c] * ratio);
                    }
                }
            } else {
                depths.clear();
                addDepths(samples, stride, depths);
                addDepths(holders, eHolderStride, depths);
                std::sort( depths.begin(), depths.end() );
                depths.erase( std::unique( depths.begin(), depths.end() ), depths.end() );
                splitBuffer(samples, stride, alphaIndex, depths, tmp);
                sortBuffer(samples, stride, tmp, order);
                splitBuffer(holders, eHolderStride, eHolderAlphaIndex, depths, tmp);
                sortBuffer(holders, eHolderStride, tmp, order);
                const std::size_t nHolders = holders.size() / eHolderStride;
                used.assign(nHolders, 0);
                std::size_t next = 0; // first holder that starts behind the sample
                double inFront = 1.; // transparency of the holders before next
                for (std::size_t i = 0; i < samples.size(); i += stride) {
                    const float* in = &samples[i];
                    double ratio;
                    if (options.volumetricHoldout) {
                        ratio = 1.;
                        for (std::size_t h = 0; h < nHolders; ++h) {
                            const float* holder = &holders[h * eHolderStride];
                            if ( (holder[DeepImage::eFront] == in[DeepImage::eFront]) && (holder[DeepImage::eBack] == in[DeepImage::eBack]) ) {
                                ratio *= 1. - holder[DeepImage::eFirstChannel];
                                used[h] = 1;
                            }
                        }
                    } else {
                        while ( (next < nHolders) && (holders[next * eHolderStride + DeepImage::eFront] <= in[DeepImage::eFront]) ) {
                            inFront *= 1. - holders[next * eHolderStride + DeepImage::eFirstChannel];
                            ++next;
                        }
                        ratio = inFront;
                    }
                    if (ratio <= 0.) {
                        continue;
                    }
                    const std::size_t at = all.size();
                    all.insert(all.end(), in, in + stride);
                    for (int c = 0; c < nChannels; ++c) {
                        all[at + DeepImage::eFirstChannel + c] = (float)(in[DeepImage::eFirstChannel + c] * ratio);
                    }
                }
                if ( options.volumetricHoldout && (alphaIndex >= 0) ) {
                    // the holders, in black
                    bool added = false;
                    for (std::size_t h = 0; h < nHolders; ++h) {
                        const float* holder = &holders[h * eHolderStride];
                        if ( used[h] || (holder[DeepImage::eFirstChannel] <= 0.f) ) {
                            continue;
                        }
                        const std::size_t at = all.size();
                        all.resize(at + stride, 0.f);
                        all[at + DeepImage::eFront] = holder[DeepImage::eFront];
                        all[at + DeepImage::eBack] = holder[DeepImage::eBack];
                        all[at + DeepImage::eFirstChannel + alphaIndex] = holder[DeepImage::eFirstChannel];
                        added = true;
                    }
                    if (added) {
                        black.assign( all.begin() + pixelStart, all.end() );
                        sortBuffer(black, stride, tmp, order);
                        std::copy( black.begin(), black.end(), all.begin() + pixelStart );
                    }
                }
            }
            counts.push_back( (unsigned int)( (all.size() - pixelStart) / stride ) );
        }
    }

    ret->allocate(counts);
    const float* src = all.empty() ? NULL : &all[0];
    std::size_t i = 0;
    for (int y = roi.y1; y < roi.y2; ++y) {
        for (int x = roi.x1; x < roi.x2; ++x, ++i) {
            if (!counts[i]) {
                continue;
            }
            std::size_t n;
            float* dst = ret->getMutableSamples(x, y, &n);
            std::copy(src, src + n * stride, dst);
            src += n * stride;
        }
    }

    return ret;
} // DeepOps::merge

NATRON_NAMESPACE_EXIT
