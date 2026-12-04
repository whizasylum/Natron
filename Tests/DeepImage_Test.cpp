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

// The deep image container and its operations (Engine/DeepImage.h): the sample layout and the sorting, the
// flattening of a pixel, and the two merges (combine, holdout), with images of different channels and bounds.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/DeepImage.h"
#include "Engine/RectI.h"

NATRON_NAMESPACE_USING

namespace {
std::vector<std::string>
rgbaChannels()
{
    std::vector<std::string> c;

    c.push_back("R");
    c.push_back("G");
    c.push_back("B");
    c.push_back("A");

    return c;
}

/// A 2x1 image at (10, 5): the first pixel has the samples given as (front, r, alpha) triples, the second none.
DeepImagePtr
makeImage(const std::vector<float>& triples,
          const std::vector<std::string>& channels = rgbaChannels())
{
    RectI bounds;

    bounds.set(10, 5, 12, 6);
    DeepImagePtr img = std::make_shared<DeepImage>(bounds, channels);
    std::vector<unsigned int> counts(2, 0);
    counts[0] = (unsigned int)(triples.size() / 3);
    img->allocate(counts);
    std::size_t n;
    float* s = img->getMutableSamples(10, 5, &n);
    const int alpha = img->getAlphaIndex();
    for (std::size_t i = 0; i < n; ++i, s += img->getStride()) {
        s[DeepImage::eFront] = triples[i * 3];
        s[DeepImage::eBack] = triples[i * 3] + 0.5f;
        s[DeepImage::eFirstChannel] = triples[i * 3 + 1];
        if (alpha >= 0) {
            s[DeepImage::eFirstChannel + alpha] = triples[i * 3 + 2];
        }
    }

    return img;
}

std::vector<float>
triples(float a0, float a1, float a2, float b0 = -1, float b1 = 0, float b2 = 0, float c0 = -1, float c1 = 0, float c2 = 0)
{
    std::vector<float> v;

    v.push_back(a0); v.push_back(a1); v.push_back(a2);
    if (b0 >= 0) {
        v.push_back(b0); v.push_back(b1); v.push_back(b2);
    }
    if (c0 >= 0) {
        v.push_back(c0); v.push_back(c1); v.push_back(c2);
    }

    return v;
}
} // namespace

TEST(DeepImage, LayoutAndAccess)
{
    DeepImagePtr img = makeImage( triples(3.f, 0.5f, 0.5f, 1.f, 0.25f, 0.25f) );

    EXPECT_EQ(6, img->getStride() );
    EXPECT_EQ(3, img->getAlphaIndex() );
    EXPECT_EQ(0, img->getChannelIndex("R") );
    EXPECT_EQ(-1, img->getChannelIndex("depth.Z") );
    EXPECT_EQ( (std::size_t)2, img->getTotalSampleCount() );
    EXPECT_EQ( (std::size_t)2, img->getSampleCount(10, 5) );
    EXPECT_EQ( (std::size_t)0, img->getSampleCount(11, 5) );
    // outside the bounds: no sample, no crash
    EXPECT_EQ( (std::size_t)0, img->getSampleCount(9, 5) );
    EXPECT_EQ( (std::size_t)0, img->getSampleCount(10, 6) );
    std::size_t n = 99;
    EXPECT_TRUE(img->getSamples(-1000, 1000, &n) == NULL);
    EXPECT_EQ( (std::size_t)0, n );

    // an image that was not allocated has no sample either
    RectI r;
    r.set(0, 0, 4, 4);
    DeepImage empty( r, rgbaChannels() );
    EXPECT_EQ( (std::size_t)0, empty.getSampleCount(1, 1) );
    EXPECT_EQ( (std::size_t)0, empty.getTotalSampleCount() );
    std::vector<unsigned int> wrong(3, 1);
    EXPECT_THROW(empty.allocate(wrong), std::invalid_argument);
}

TEST(DeepImage, SortSamples)
{
    DeepImagePtr img = makeImage( triples(3.f, 0.3f, 0.5f, 1.f, 0.1f, 0.25f, 2.f, 0.2f, 0.75f) );

    img->sortSamples();
    std::size_t n;
    const float* s = img->getSamples(10, 5, &n);
    ASSERT_EQ( (std::size_t)3, n );
    for (int i = 0; i < 3; ++i) {
        // the whole sample moves with its depth
        EXPECT_FLOAT_EQ( (float)(i + 1), s[i * 6 + DeepImage::eFront] );
        EXPECT_FLOAT_EQ( (float)(i + 1) + 0.5f, s[i * 6 + DeepImage::eBack] );
        EXPECT_FLOAT_EQ( 0.1f * (i + 1), s[i * 6 + DeepImage::eFirstChannel] );
    }
}

TEST(DeepImage, FlattenPixel)
{
    DeepImagePtr img = makeImage( triples(1.f, 0.25f, 0.25f, 2.f, 0.5f, 0.5f, 3.f, 1.f, 1.f) );
    std::size_t n;
    const float* s = img->getSamples(10, 5, &n);
    const int channels[3] = { 0, 3, -1 }; // R, A, a channel that is not there
    float out[3] = { 9.f, 9.f, 9.f };

    DeepOps::flattenPixel(s, n, img->getStride(), img->getAlphaIndex(), channels, 3, out);
    // 0.25 + 0.5 * 0.75 + 1 * 0.75 * 0.5
    EXPECT_FLOAT_EQ(1.f, out[0]);
    EXPECT_FLOAT_EQ(1.f, out[1]);
    EXPECT_FLOAT_EQ(0.f, out[2]);

    // no sample: black
    DeepOps::flattenPixel(NULL, 0, img->getStride(), img->getAlphaIndex(), channels, 3, out);
    EXPECT_FLOAT_EQ(0.f, out[0]);
    EXPECT_FLOAT_EQ(0.f, out[1]);

    // without an alpha channel the first sample hides the others
    std::vector<std::string> onlyR(1, "R");
    DeepImagePtr opaque = makeImage(triples(1.f, 0.25f, 0.f, 2.f, 0.5f, 0.f), onlyR);
    s = opaque->getSamples(10, 5, &n);
    DeepOps::flattenPixel(s, n, opaque->getStride(), opaque->getAlphaIndex(), channels, 1, out);
    EXPECT_FLOAT_EQ(0.25f, out[0]);
}

TEST(DeepImage, MergeCombine)
{
    std::vector<std::string> other;

    other.push_back("R");
    other.push_back("id.x"); // a channel that the first image does not have
    other.push_back("A");
    std::vector<DeepImageConstPtr> inputs;
    inputs.push_back( makeImage( triples(1.f, 0.1f, 0.5f, 3.f, 0.3f, 0.5f) ) );
    inputs.push_back( DeepImageConstPtr() ); // an input that is not connected
    inputs.push_back( makeImage(triples(2.f, 0.2f, 0.5f, 3.f, 0.4f, 0.25f), other) );
    RectI roi;
    roi.set(9, 5, 12, 6); // one pixel more than the inputs on the left
    DeepImagePtr out = DeepOps::merge(inputs, roi, eDeepMergeCombine);

    ASSERT_EQ( 5, out->getChannelsCount() );
    EXPECT_EQ( 4, out->getChannelIndex("id.x") );
    EXPECT_EQ( (std::size_t)0, out->getSampleCount(9, 5) );
    EXPECT_EQ( (std::size_t)0, out->getSampleCount(11, 5) );
    std::size_t n;
    const float* s = out->getSamples(10, 5, &n);
    ASSERT_EQ( (std::size_t)4, n );
    const int stride = out->getStride();
    // sorted by depth; at the same depth the sample of the first input comes first
    const float fronts[4] = { 1.f, 2.f, 3.f, 3.f };
    const float reds[4] = { 0.1f, 0.2f, 0.3f, 0.4f };
    const float alphas[4] = { 0.5f, 0.5f, 0.5f, 0.25f };
    for (int i = 0; i < 4; ++i) {
        EXPECT_FLOAT_EQ(fronts[i], s[i * stride + DeepImage::eFront]);
        EXPECT_FLOAT_EQ(reds[i], s[i * stride + DeepImage::eFirstChannel]);
        EXPECT_FLOAT_EQ(alphas[i], s[i * stride + DeepImage::eFirstChannel + out->getAlphaIndex()]);
    }
    // the channel that an input does not have is 0 in its samples
    EXPECT_FLOAT_EQ(0.f, s[0 * stride + DeepImage::eFirstChannel + 4]);
}

TEST(DeepImage, MergeHoldout)
{
    std::vector<DeepImageConstPtr> inputs;

    inputs.push_back( makeImage( triples(1.f, 0.8f, 0.5f, 2.f, 0.8f, 0.5f, 4.f, 0.8f, 0.5f) ) );
    inputs.push_back( makeImage( triples(2.f, 0.f, 0.5f, 3.f, 0.f, 0.75f) ) );
    RectI roi;
    roi.set(10, 5, 12, 6);
    DeepImagePtr out = DeepOps::merge(inputs, roi, eDeepMergeHoldout);
    std::size_t n;
    const float* s = out->getSamples(10, 5, &n);

    // only the samples of the first input, each multiplied by the transparency of what is strictly in front
    ASSERT_EQ( (std::size_t)3, n );
    const int stride = out->getStride();
    const float held[3] = { 1.f, 1.f, 0.5f * 0.25f };
    for (int i = 0; i < 3; ++i) {
        EXPECT_FLOAT_EQ(0.8f * held[i], s[i * stride + DeepImage::eFirstChannel]);
        EXPECT_FLOAT_EQ(0.5f * held[i], s[i * stride + DeepImage::eFirstChannel + 3]);
    }
    EXPECT_FLOAT_EQ(4.f, s[2 * stride + DeepImage::eFront]);

    // nothing to hold out is an error of the caller
    std::vector<DeepImageConstPtr> none(2);
    EXPECT_THROW(DeepOps::merge(none, roi, eDeepMergeHoldout), std::invalid_argument);
}

namespace {
/// A pixel of samples given as (front, back, red, alpha), flattened to (red, alpha) both ways
void
flattenBothWays(const std::vector<float>& quads,
                float plain[2],
                float volumetric[2])
{
    RectI bounds;

    bounds.set(0, 0, 1, 1);
    DeepImage img( bounds, rgbaChannels() );
    std::vector<unsigned int> counts( 1, (unsigned int)(quads.size() / 4) );
    img.allocate(counts);
    std::size_t n;
    float* s = img.getMutableSamples(0, 0, &n);
    for (std::size_t i = 0; i < n; ++i, s += img.getStride()) {
        s[DeepImage::eFront] = quads[i * 4];
        s[DeepImage::eBack] = quads[i * 4 + 1];
        s[DeepImage::eFirstChannel] = quads[i * 4 + 2];
        s[DeepImage::eFirstChannel + 3] = quads[i * 4 + 3];
    }
    img.sortSamples();
    const float* sorted = img.getSamples(0, 0, &n);
    const int channels[2] = { 0, 3 };
    std::vector<float> scratch;
    DeepOps::flattenPixel(sorted, n, img.getStride(), img.getAlphaIndex(), channels, 2, plain);
    DeepOps::flattenPixelVolumetric(sorted, n, img.getStride(), img.getAlphaIndex(), channels, 2, volumetric, scratch);
}

std::vector<float>
quads(const float* values,
      std::size_t n)
{
    return std::vector<float>(values, values + n);
}
} // namespace

// Samples with a thickness that overlap in depth are volumes: split and mixed ("Interpreting OpenEXR Deep Pixels")
TEST(DeepImage, FlattenVolumetric)
{
    float plain[2], volumetric[2];

    // no overlap (the second starts where the first ends): both ways are the same
    const float apart[] = { 1.f, 2.f, 0.25f, 0.5f,   2.f, 3.f, 0.5f, 0.5f,   5.f, 5.f, 1.f, 1.f };
    flattenBothWays(quads(apart, 12), plain, volumetric);
    EXPECT_FLOAT_EQ(0.25f + 0.5f * 0.5f + 1.f * 0.25f, plain[0]);
    EXPECT_FLOAT_EQ(plain[0], volumetric[0]);
    EXPECT_FLOAT_EQ(plain[1], volumetric[1]);

    // two volumes that fill the same depths, one red and one black, of the same density: each gives half of the
    // light of the two together (alpha 0.75), whatever their order. Whole samples: the first one hides the other.
    const float same[] = { 1.f, 2.f, 0.5f, 0.5f,   1.f, 2.f, 0.f, 0.5f };
    flattenBothWays(quads(same, 8), plain, volumetric);
    EXPECT_FLOAT_EQ(0.5f, plain[0]);
    EXPECT_NEAR(0.375f, volumetric[0], 1e-6);
    EXPECT_NEAR(0.75f, volumetric[1], 1e-6);
    const float sameOtherOrder[] = { 1.f, 2.f, 0.f, 0.5f,   1.f, 2.f, 0.5f, 0.5f };
    flattenBothWays(quads(sameOtherOrder, 8), plain, volumetric);
    EXPECT_NEAR(0.375f, volumetric[0], 1e-6);

    // an opaque black surface in the middle of a white volume of alpha 0.75: half of the volume is in front of
    // it, with the alpha 1 - sqrt(1 - 0.75) = 0.5. Whole samples: all the volume is in front.
    const float inside[] = { 0.f, 2.f, 0.75f, 0.75f,   1.f, 1.f, 0.f, 1.f };
    flattenBothWays(quads(inside, 8), plain, volumetric);
    EXPECT_FLOAT_EQ(0.75f, plain[0]);
    EXPECT_NEAR(0.5f, volumetric[0], 1e-6);
    EXPECT_NEAR(1.f, volumetric[1], 1e-6);

    // two volumes that overlap in part, [0, 2] and [1, 3], both of alpha 0.75 (0.5 per unit of depth), white and
    // black: [0, 1] white 0.5, then [1, 2] both mixed (alpha 0.75, white 0.375), then [2, 3] black.
    const float partly[] = { 0.f, 2.f, 0.75f, 0.75f,   1.f, 3.f, 0.f, 0.75f };
    flattenBothWays(quads(partly, 8), plain, volumetric);
    EXPECT_NEAR(0.5f + 0.375f * 0.5f, volumetric[0], 1e-6);
    EXPECT_NEAR(1.f - 0.25f * 0.25f, volumetric[1], 1e-6);
    // the alpha does not depend on the way: the transparencies multiply
    EXPECT_NEAR(plain[1], volumetric[1], 1e-6);
}
