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
#include <map>
#include <mutex>
#include <stdexcept>
#include <vector>

#include <OpenEXR/ImfChannelList.h>
#include <OpenEXR/ImfDeepFrameBuffer.h>
#include <OpenEXR/ImfDeepScanLineInputPart.h>
#include <OpenEXR/ImfDeepTiledInputPart.h>
#include <OpenEXR/ImfHeader.h>
#include <OpenEXR/ImfMultiPartInputFile.h>
#include <OpenEXR/ImfPartType.h>
#include <OpenEXR/ImfTileDescription.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include <SequenceParsing.h>

#include "Engine/FileSystemModel.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeMetadata.h"
#include "Engine/Project.h"
#include "Engine/RectD.h"

NATRON_NAMESPACE_ENTER

namespace {
/// What the header of a deep file says, in the coordinates of Natron (rows from the bottom of the display window)
struct DeepFileInfo
{
    int part; // the first deep part of the file
    bool tiled;
    int tileHeight;
    RectI dataWindow;
    RectI format;
    int displayTop; // the row of the file that is the row 0 of Natron is displayTop: y = displayTop - row
    int fileMinX, fileMinY, fileMaxY; // the data window in the coordinates of the file
    std::vector<std::string> channels; // of the DeepImage, in its order
    std::vector<std::string> fileChannels; // their names in the file
    std::string frontChannel, backChannel; // names in the file, empty if not there
};

DeepFileInfo
readDeepFileInfo(Imf::MultiPartInputFile& file,
                 const std::string& filename)
{
    DeepFileInfo info;

    info.part = -1;
    for (int i = 0; i < file.parts(); ++i) {
        const Imf::Header& h = file.header(i);
        if ( h.hasType() && ( (h.type() == Imf::DEEPSCANLINE) || (h.type() == Imf::DEEPTILE) ) ) {
            info.part = i;
            break;
        }
    }
    if (info.part < 0) {
        throw std::runtime_error(filename + ": this OpenEXR file has no deep data");
    }
    const Imf::Header& header = file.header(info.part);
    info.tiled = (header.type() == Imf::DEEPTILE);
    info.tileHeight = info.tiled ? (int)header.tileDescription().ySize : 1;
    const Imath::Box2i dw = header.dataWindow();
    const Imath::Box2i disp = header.displayWindow();
    info.displayTop = disp.max.y;
    info.fileMinX = dw.min.x;
    info.fileMinY = dw.min.y;
    info.fileMaxY = dw.max.y;
    info.dataWindow.set(dw.min.x, disp.max.y - dw.max.y, dw.max.x + 1, disp.max.y - dw.min.y + 1);
    info.format.set(disp.min.x, 0, disp.max.x + 1, disp.max.y - disp.min.y + 1);

    // The colour first, in the order of Natron, then the other channels in the order of the file (alphabetical)
    static const char* const rgba[4] = { "R", "G", "B", "A" };
    const Imf::ChannelList& channels = header.channels();
    for (int c = 0; c < 4; ++c) {
        if ( channels.findChannel(rgba[c]) ) {
            info.channels.push_back(rgba[c]);
            info.fileChannels.push_back(rgba[c]);
        }
    }
    for (Imf::ChannelList::ConstIterator it = channels.begin(); it != channels.end(); ++it) {
        const std::string name = it.name();
        if (name == "Z") {
            info.frontChannel = name;
        } else if (name == "ZBack") {
            info.backChannel = name;
        } else if ( std::find(info.fileChannels.begin(), info.fileChannels.end(), name) == info.fileChannels.end() ) {
            info.channels.push_back(name);
            info.fileChannels.push_back(name);
        }
    }

    return info;
} // readDeepFileInfo
} // namespace

struct DeepReadPrivate
{
    KnobFileWPtr filename;
    KnobIntWPtr firstFrame, lastFrame;

    // The headers already read, by file name: the region of definition is asked many times
    std::mutex infoMutex;
    std::map<std::string, DeepFileInfo> infos;

    DeepFileInfo getInfo(const std::string& filename)
    {
        {
            std::lock_guard<std::mutex> l(infoMutex);
            std::map<std::string, DeepFileInfo>::const_iterator found = infos.find(filename);
            if ( found != infos.end() ) {
                return found->second;
            }
        }
        Imf::MultiPartInputFile file( filename.c_str() );
        DeepFileInfo info = readDeepFileInfo(file, filename);
        std::lock_guard<std::mutex> l(infoMutex);
        if (infos.size() > 4096) {
            infos.clear();
        }
        infos[filename] = info;

        return info;
    }
};

DeepRead::DeepRead(NodePtr n)
    : DeepEffect(n)
    , _imp( new DeepReadPrivate() )
{
}

DeepRead::~DeepRead()
{
}

std::string
DeepRead::getPluginDescription() const
{
    return "Reads deep data from OpenEXR files: each pixel has any number of samples, each with a depth. "
           "Viewed directly, the node shows the samples flattened. Outside the frame range, the first or the last frame is read.";
}

void
DeepRead::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobFilePtr filename = AppManager::createKnob<KnobFile>( this, tr("File") );

    filename->setName(kDeepReadParamFilename);
    filename->setAsInputImage();
    filename->setAnimationEnabled(false);
    filename->setHintToolTip( tr("The deep OpenEXR file, or the sequence of files with the frame number written "
                                 "#### or %04d.") );
    page->addKnob(filename);
    _imp->filename = filename;

    KnobIntPtr firstFrame = AppManager::createKnob<KnobInt>( this, tr("First Frame") );
    firstFrame->setName(kDeepReadParamFirstFrame);
    firstFrame->setAnimationEnabled(false);
    firstFrame->disableSlider();
    firstFrame->setDefaultValue(1);
    firstFrame->setAddNewLine(false);
    firstFrame->setHintToolTip( tr("The first frame of the sequence: it is read for the frames before it.") );
    page->addKnob(firstFrame);
    _imp->firstFrame = firstFrame;

    KnobIntPtr lastFrame = AppManager::createKnob<KnobInt>( this, tr("Last Frame") );
    lastFrame->setName(kDeepReadParamLastFrame);
    lastFrame->setAnimationEnabled(false);
    lastFrame->disableSlider();
    lastFrame->setDefaultValue(1);
    lastFrame->setHintToolTip( tr("The last frame of the sequence: it is read for the frames after it.") );
    page->addKnob(lastFrame);
    _imp->lastFrame = lastFrame;
}

bool
DeepRead::knobChanged(KnobI* k,
                      ValueChangedReasonEnum reason,
                      ViewSpec /*view*/,
                      double /*time*/,
                      bool /*originatedFromMainThread*/)
{
    KnobFilePtr filename = _imp->filename.lock();

    if ( ( k == _imp->firstFrame.lock().get() ) || ( k == _imp->lastFrame.lock().get() ) ) {
        // the format is the one of the first frame
        ignore_result( refreshMetadata_public(true) );

        return true;
    }
    if ( k != filename.get() ) {
        return false;
    }
    purgeCaches();
    if ( (reason == eValueChangedReasonUserEdited) || (reason == eValueChangedReasonNatronGuiEdited) ) {
        // A sequence chosen by the user: its frame range. A script sets the range itself.
        std::string pattern = filename->getValue();
        getApp()->getProject()->canonicalizePath(pattern);
        SequenceParsing::SequenceFromPattern sequence;
        FileSystemModel::filesListFromPattern(pattern, &sequence);
        if (sequence.size() > 1) {
            _imp->firstFrame.lock()->setValue(sequence.begin()->first);
            _imp->lastFrame.lock()->setValue(sequence.rbegin()->first);
        }
    }
    // the format of the node is the one of the file
    ignore_result( refreshMetadata_public(true) );

    return true;
}

void
DeepRead::purgeCaches()
{
    {
        std::lock_guard<std::mutex> l(_imp->infoMutex);
        _imp->infos.clear();
    }
    DeepEffect::purgeCaches();
}

std::string
DeepRead::getFileNameAtTime(double time,
                            ViewIdx view) const
{
    const int first = _imp->firstFrame.lock()->getValue();
    const int last = std::max( first, _imp->lastFrame.lock()->getValue() );
    const int frame = std::max( first, std::min( last, (int)std::floor(time + 0.5) ) );

    return _imp->filename.lock()->getFileName( frame, ViewSpec(view) );
}

void
DeepRead::getFrameRange(double *first,
                        double *last)
{
    *first = _imp->firstFrame.lock()->getValue();
    *last = std::max( *first, (double)_imp->lastFrame.lock()->getValue() );
}

StatusEnum
DeepRead::getRegionOfDefinition(U64 /*hash*/,
                                double time,
                                const RenderScale & /*scale*/,
                                ViewIdx view,
                                RectD* rod)
{
    const std::string filename = getFileNameAtTime(time, view);

    if ( filename.empty() ) {
        setPersistentMessage( eMessageTypeError, tr("No file is set.").toStdString() );

        return eStatusFailed;
    }
    try {
        const DeepFileInfo info = _imp->getInfo(filename);
        rod->x1 = info.dataWindow.x1;
        rod->y1 = info.dataWindow.y1;
        rod->x2 = info.dataWindow.x2;
        rod->y2 = info.dataWindow.y2;
    } catch (const std::exception& e) {
        setPersistentMessage( eMessageTypeError, e.what() );

        return eStatusFailed;
    }

    return eStatusOK;
}

StatusEnum
DeepRead::getPreferredMetadata(NodeMetadata& metadata)
{
    metadata.setIsFrameVarying(true);
    metadata.setOutputPremult(eImagePremultiplicationPremultiplied);
    try {
        const std::string filename = getFileNameAtTime( _imp->firstFrame.lock()->getValue(), ViewIdx(0) );
        if ( !filename.empty() ) {
            metadata.setOutputFormat(_imp->getInfo(filename).format);
        }
    } catch (const std::exception&) {
        // no file yet, or not there: the error is given when the node is rendered
    }

    return eStatusOK;
}

DeepImageConstPtr
DeepRead::renderDeep(const DeepRenderArgs& args)
{
    const std::string filename = getFileNameAtTime(args.time, args.view);

    if ( filename.empty() ) {
        throw std::runtime_error( tr("No file is set.").toStdString() );
    }
    Imf::MultiPartInputFile file( filename.c_str() );
    const DeepFileInfo info = readDeepFileInfo(file, filename);
    if ( !args.roi.intersects(info.dataWindow) ) {
        return std::make_shared<DeepImage>(args.roi, info.channels);
    }
    const RectI region = args.roi.intersect(info.dataWindow);

    // The rows of the file to read (whole tiles for a tiled file), over the whole width of the data window
    int fileY1 = info.displayTop - (region.y2 - 1);
    int fileY2 = info.displayTop - region.y1; // included
    if (info.tiled) {
        fileY1 = info.fileMinY + ( (fileY1 - info.fileMinY) / info.tileHeight ) * info.tileHeight;
        fileY2 = std::min(info.fileMaxY, info.fileMinY + ( (fileY2 - info.fileMinY) / info.tileHeight + 1 ) * info.tileHeight - 1);
    }
    const int width = info.dataWindow.width();
    const int rows = fileY2 - fileY1 + 1;
    RectI bounds;
    bounds.set(info.dataWindow.x1, info.displayTop - fileY2, info.dataWindow.x2, info.displayTop - fileY1 + 1);

    std::unique_ptr<Imf::DeepScanLineInputPart> scanLines;
    std::unique_ptr<Imf::DeepTiledInputPart> tiles;
    int tileY1 = 0, tileY2 = 0;
    if (info.tiled) {
        tiles.reset( new Imf::DeepTiledInputPart(file, info.part) );
        tileY1 = (fileY1 - info.fileMinY) / info.tileHeight;
        tileY2 = (fileY2 - info.fileMinY) / info.tileHeight;
    } else {
        scanLines.reset( new Imf::DeepScanLineInputPart(file, info.part) );
    }

    // The frame buffer addresses a pixel of the file by base + x * xStride + y * yStride, for the sample counts
    // and for the arrays of pointers to the samples of each channel: pixelBase() gives the base for our arrays,
    // which start at the first pixel that is read.
    const std::ptrdiff_t firstPixel = (std::ptrdiff_t)info.fileMinX + (std::ptrdiff_t)fileY1 * width;

    // 1. the number of samples of each pixel, in the order of the file (rows from the top)
    std::vector<unsigned int> fileCounts( (std::size_t)width * rows );
    Imf::DeepFrameBuffer frameBuffer;
    frameBuffer.insertSampleCountSlice( Imf::Slice( Imf::UINT,
                                                     (char*)( &fileCounts[0] ) - firstPixel * (std::ptrdiff_t)sizeof(unsigned int),
                                                     sizeof(unsigned int), sizeof(unsigned int) * width ) );
    if (info.tiled) {
        tiles->setFrameBuffer(frameBuffer);
        tiles->readPixelSampleCounts(0, tiles->numXTiles() - 1, tileY1, tileY2);
    } else {
        scanLines->setFrameBuffer(frameBuffer);
        scanLines->readPixelSampleCounts(fileY1, fileY2);
    }
    if ( isAborted(args) ) {
        return DeepImageConstPtr();
    }

    // 2. the image, rows from the bottom
    DeepImagePtr image = std::make_shared<DeepImage>(bounds, info.channels);
    {
        std::vector<unsigned int> counts( fileCounts.size() );
        for (int r = 0; r < rows; ++r) {
            std::copy( fileCounts.begin() + (std::size_t)(rows - 1 - r) * width, fileCounts.begin() + (std::size_t)(rows - r) * width,
                       counts.begin() + (std::size_t)r * width );
        }
        image->allocate(counts);
    }

    // 3. the samples, read in place: for each channel, a pointer per pixel of the file to its value in the first
    // sample of the pixel, the values of the next samples being a sample further
    const int stride = image->getStride();
    std::vector<int> slots; // where each channel read goes in a sample
    std::vector<std::string> names; // and its name in the file
    if ( !info.frontChannel.empty() ) {
        slots.push_back(DeepImage::eFront);
        names.push_back(info.frontChannel);
    }
    if ( !info.backChannel.empty() ) {
        slots.push_back(DeepImage::eBack);
        names.push_back(info.backChannel);
    }
    for (std::size_t c = 0; c < info.fileChannels.size(); ++c) {
        slots.push_back(DeepImage::eFirstChannel + (int)c);
        names.push_back(info.fileChannels[c]);
    }
    std::vector<std::vector<float*> > pointers( slots.size(), std::vector<float*>( fileCounts.size() ) );
    for (int r = 0; r < rows; ++r) {
        const int y = info.displayTop - (fileY1 + r);
        for (int i = 0; i < width; ++i) {
            std::size_t count;
            float* samples = image->getMutableSamples(bounds.x1 + i, y, &count);
            for (std::size_t c = 0; c < slots.size(); ++c) {
                pointers[c][(std::size_t)r * width + i] = samples ? samples + slots[c] : NULL;
            }
        }
    }
    for (std::size_t c = 0; c < slots.size(); ++c) {
        frameBuffer.insert( names[c], Imf::DeepSlice( Imf::FLOAT,
                                                      (char*)( &pointers[c][0] ) - firstPixel * (std::ptrdiff_t)sizeof(float*),
                                                      sizeof(float*), sizeof(float*) * width, sizeof(float) * stride ) );
    }
    if (info.tiled) {
        tiles->setFrameBuffer(frameBuffer);
        tiles->readTiles(0, tiles->numXTiles() - 1, tileY1, tileY2);
    } else {
        scanLines->setFrameBuffer(frameBuffer);
        scanLines->readPixels(fileY1, fileY2);
    }

    // A file without ZBack has samples without thickness
    if ( info.backChannel.empty() ) {
        for (int y = bounds.y1; y < bounds.y2; ++y) {
            for (int x = bounds.x1; x < bounds.x2; ++x) {
                std::size_t count;
                float* samples = image->getMutableSamples(x, y, &count);
                for (std::size_t s = 0; s < count; ++s, samples += stride) {
                    samples[DeepImage::eBack] = samples[DeepImage::eFront];
                }
            }
        }
    }
    image->sortSamples();

    return image;
} // DeepRead::renderDeep

NATRON_NAMESPACE_EXIT
