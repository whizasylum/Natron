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

#include "DeepNodes.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfDeepFrameBuffer.h>
#include <OpenEXR/ImfDeepScanLineOutputPart.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfMultiPartOutputFile.h>
#include <OpenEXR/ImfPartType.h>

#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/RectD.h"
#include "Engine/RenderScale.h"
#include "Engine/RenderStats.h"
#include "Engine/TimeLine.h"

NATRON_NAMESPACE_ENTER

/// The rows written at once: the memory of a frame being written is the one of a band
static const int kDeepWriteBandRows = 64;

std::string
DeepWrite::getPluginDescription() const
{
    return "Writes the deep data of its input to deep OpenEXR files (scan lines, 32-bit float), one per frame: the "
           "button \"Write files\" writes the frames from First Frame to Last Frame. The node passes its input on "
           "unchanged.";
}

void
DeepWrite::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobOutputFilePtr filename = AppManager::createKnob<KnobOutputFile>( this, tr("File") );

    filename->setName(kDeepWriteParamFilename);
    filename->setAsOutputImageFile();
    filename->setAnimationEnabled(false);
    filename->setHintToolTip( tr("The deep OpenEXR file to write, with the frame number written #### or %04d for a "
                                 "sequence.") );
    page->addKnob(filename);
    _filename = filename;

    KnobIntPtr firstFrame = AppManager::createKnob<KnobInt>( this, tr("First Frame") );
    firstFrame->setName(kDeepWriteParamFirstFrame);
    firstFrame->setAnimationEnabled(false);
    firstFrame->disableSlider();
    firstFrame->setDefaultValue(1);
    firstFrame->setAddNewLine(false);
    page->addKnob(firstFrame);
    _firstFrame = firstFrame;

    KnobIntPtr lastFrame = AppManager::createKnob<KnobInt>( this, tr("Last Frame") );
    lastFrame->setName(kDeepWriteParamLastFrame);
    lastFrame->setAnimationEnabled(false);
    lastFrame->disableSlider();
    lastFrame->setDefaultValue(1);
    page->addKnob(lastFrame);
    _lastFrame = lastFrame;

    KnobButtonPtr write = AppManager::createKnob<KnobButton>( this, tr("Write files") );
    write->setName(kDeepWriteParamWrite);
    write->setHintToolTip( tr("Writes the frames from First Frame to Last Frame. Natron waits until it is done.") );
    page->addKnob(write);
    _write = write;
}

DeepImageConstPtr
DeepWrite::renderDeep(const DeepRenderArgs& args)
{
    return getDeepInput(0, args);
}

bool
DeepWrite::knobChanged(KnobI* k,
                       ValueChangedReasonEnum /*reason*/,
                       ViewSpec /*view*/,
                       double /*time*/,
                       bool /*originatedFromMainThread*/)
{
    if ( k != _write.lock().get() ) {
        return false;
    }
    const int first = _firstFrame.lock()->getValue();
    const int last = std::max( first, _lastFrame.lock()->getValue() );
    NodePtr node = getNode();
    clearPersistentMessage(false);
    getApp()->progressStart(node, tr("Writing deep files").toStdString(), std::string(), true);
    try {
        for (int frame = first; frame <= last; ++frame) {
            writeFrame(frame);
            if ( !getApp()->progressUpdate( node, (frame - first + 1) / (double)(last - first + 1) ) ) {
                break;
            }
        }
    } catch (const std::exception& e) {
        setPersistentMessage( eMessageTypeError, e.what() );
        if ( appPTR->isBackground() ) {
            std::cerr << node->getLabel() << ": " << e.what() << std::endl;
        }
    }
    getApp()->progressEnd(node);

    return true;
}

void
DeepWrite::writeFrame(int frame)
{
    const ViewIdx view(0);
    std::string filename = _filename.lock()->generateFileNameAtTime( frame, ViewSpec(view) ).toStdString();

    if ( filename.empty() ) {
        throw std::runtime_error( tr("No file is set.").toStdString() );
    }
    getApp()->getProject()->canonicalizePath(filename);
    if ( !getInput(0) ) {
        throw std::runtime_error( tr("The input is not connected.").toStdString() );
    }
    {
        const QFileInfo info( QString::fromUtf8( filename.c_str() ) );
        if ( !info.dir().exists() && !QDir().mkpath( info.dir().absolutePath() ) ) {
            throw std::runtime_error( tr("Cannot create the folder %1.").arg( info.dir().absolutePath() ).toStdString() );
        }
    }

    // The nodes upstream need the state of a render on this thread: some ask for the image of an input
    NodePtr node = getNode();
    AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(false, 0);
    ParallelRenderArgsSetter frameRenderArgs( frame, view,
                                              false, // isRenderUserInteraction
                                              true, // isSequential
                                              abortInfo,
                                              node, // tree root
                                              0, // texture index
                                              getApp()->getTimeLine().get(),
                                              NodePtr(), // rotoPaint node
                                              false, // isAnalysis
                                              false, // draft
                                              RenderStatsPtr() );
    RectD rod;
    bool isProjectFormat;
    if (getRegionOfDefinition_public(getRenderHash(), frame, RenderScale(), view, &rod, &isProjectFormat) == eStatusFailed) {
        throw std::runtime_error( tr("The region of the input cannot be known at frame %1.").arg(frame).toStdString() );
    }
    {
        // what each node upstream is asked for, as a render does: the images of the inputs come from that
        FrameRequestMap request;
        if (EffectInstance::computeRequestPass(frame, view, 0, rod, node, request) == eStatusFailed) {
            throw std::runtime_error( tr("The nodes upstream cannot be rendered at frame %1.").arg(frame).toStdString() );
        }
        frameRenderArgs.updateNodesRequest(request);
    }
    RectI region = rod.toPixelEnclosing(0, 1.);
    const RectI format = getOutputFormat();
    // Natron's row y is the row top - y of the file (see DeepRead)
    const int top = format.height() - 1 + format.y1;
    if ( region.isNull() ) {
        // an OpenEXR file has at least one pixel
        region.set(format.x1, format.y1, format.x1 + 1, format.y1 + 1);
    }

    // The channels are those of the first band that has samples
    DeepRenderArgs args;
    args.time = frame;
    args.view = view;
    std::vector<std::string> channels;
    for (int y2 = region.y2; y2 > region.y1 && channels.empty(); ) {
        const int y1 = std::max(region.y1, ( (y2 - 1) / kDeepWriteBandRows - ( (y2 - 1) < 0 ? 1 : 0 ) ) * kDeepWriteBandRows);
        args.roi.set(region.x1, y1, region.x2, y2);
        DeepImageConstPtr band = getDeepImage(args);
        if ( band && band->getTotalSampleCount() ) {
            channels = band->getChannels();
        }
        y2 = y1;
    }
    if ( channels.empty() ) {
        static const char* const names[4] = { "R", "G", "B", "A" };
        channels.assign(names, names + 4);
    }

    Imf::Header header( Imath::Box2i( Imath::V2i(format.x1, 0), Imath::V2i(format.x2 - 1, format.height() - 1) ),
                        Imath::Box2i( Imath::V2i(region.x1, top - (region.y2 - 1) ), Imath::V2i(region.x2 - 1, top - region.y1) ) );
    header.setType(Imf::DEEPSCANLINE);
    header.compression() = Imf::ZIPS_COMPRESSION;
    for (std::size_t c = 0; c < channels.size(); ++c) {
        header.channels().insert( channels[c], Imf::Channel(Imf::FLOAT) );
    }
    header.channels().insert( "Z", Imf::Channel(Imf::FLOAT) );
    header.channels().insert( "ZBack", Imf::Channel(Imf::FLOAT) );

    Imf::MultiPartOutputFile file(filename.c_str(), &header, 1);
    Imf::DeepScanLineOutputPart part(file, 0);
    const int width = region.width();
    std::vector<unsigned int> counts;
    std::vector<std::vector<const float*> > pointers(channels.size() + 2);

    // from the top of the image, which is the start of the file
    for (int y2 = region.y2; y2 > region.y1; ) {
        const int y1 = std::max(region.y1, ( (y2 - 1) / kDeepWriteBandRows - ( (y2 - 1) < 0 ? 1 : 0 ) ) * kDeepWriteBandRows);
        const int rows = y2 - y1;
        args.roi.set(region.x1, y1, region.x2, y2);
        DeepImageConstPtr band = getDeepImage(args);
        if (!band) {
            throw std::runtime_error( tr("No deep data at frame %1.").arg(frame).toStdString() );
        }
        // where each channel of the file is in a sample of the band
        std::vector<int> slots(channels.size() + 2);
        for (std::size_t c = 0; c < channels.size(); ++c) {
            const int index = band->getChannelIndex(channels[c]);
            if ( (index < 0) && band->getTotalSampleCount() ) {
                throw std::runtime_error( tr("The channels of the deep data change inside frame %1 (%2).")
                                          .arg(frame).arg( QString::fromUtf8( channels[c].c_str() ) ).toStdString() );
            }
            slots[c] = DeepImage::eFirstChannel + index;
        }
        slots[channels.size()] = DeepImage::eFront;
        slots[channels.size() + 1] = DeepImage::eBack;

        counts.assign( (std::size_t)width * rows, 0 );
        for (std::size_t c = 0; c < pointers.size(); ++c) {
            pointers[c].assign( (std::size_t)width * rows, (const float*)NULL );
        }
        const int fileY1 = top - (y2 - 1);
        for (int r = 0; r < rows; ++r) {
            const int y = top - (fileY1 + r);
            for (int i = 0; i < width; ++i) {
                std::size_t count;
                const float* samples = band->getSamples(region.x1 + i, y, &count);
                const std::size_t at = (std::size_t)r * width + i;
                counts[at] = (unsigned int)count;
                if (samples) {
                    for (std::size_t c = 0; c < pointers.size(); ++c) {
                        pointers[c][at] = samples + slots[c];
                    }
                }
            }
        }
        // The frame buffer addresses a pixel of the file by base + x * xStride + y * yStride
        const std::ptrdiff_t firstPixel = (std::ptrdiff_t)region.x1 + (std::ptrdiff_t)fileY1 * width;
        const std::size_t sampleStride = sizeof(float) * band->getStride();
        Imf::DeepFrameBuffer frameBuffer;
        frameBuffer.insertSampleCountSlice( Imf::Slice( Imf::UINT,
                                                         (char*)( &counts[0] ) - firstPixel * (std::ptrdiff_t)sizeof(unsigned int),
                                                         sizeof(unsigned int), sizeof(unsigned int) * width ) );
        for (std::size_t c = 0; c < pointers.size(); ++c) {
            const char* name = (c < channels.size() ) ? channels[c].c_str() : ( (c == channels.size() ) ? "Z" : "ZBack" );
            frameBuffer.insert( name, Imf::DeepSlice( Imf::FLOAT,
                                                      (char*)( &pointers[c][0] ) - firstPixel * (std::ptrdiff_t)sizeof(float*),
                                                      sizeof(float*), sizeof(float*) * width, sampleStride ) );
        }
        part.setFrameBuffer(frameBuffer);
        part.writePixels(rows);
        y2 = y1;
    }
} // DeepWrite::writeFrame

NATRON_NAMESPACE_EXIT
