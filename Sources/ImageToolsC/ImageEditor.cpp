//
//  ImageEditor.cpp
//  ImageTools
//
//  Created by Evgenij Lutz on 31.10.25.
//

#define _LIBCPP_REMOVE_TRANSITIVE_INCLUDES
#include <ImageToolsC/ImageEditor.hpp>
#include <LCMS2C/LCMS2C.hpp>


ImageEditor::ImageEditor(ImageContainer* fn_nonnull image):
_referenceCounter(1),
_image(image) {
    //
}


ImageEditor::~ImageEditor() {
    ImageContainerRelease(_image);
}


ImageEditor* fn_nonnull ImageEditor::create(ImageContainer* fn_nonnull image fn_noescape) {
    return new ImageEditor(image->copy());
}


ImageEditor* fn_nonnull ImageEditor::createConsuming(ImageContainer* fn_nonnull image) {
    return new ImageEditor(image);
}


ImageEditor* fn_nonnull ImageEditor::create(ImageEditor* fn_nonnull editor fn_noescape) {
    return new ImageEditor(editor->_image->copy());
}


ImageEditor* fn_nullable ImageEditor::load(const char* fn_nullable path fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB, ImageToolsError* fn_nullable error fn_noescape) SWIFT_RETURNS_RETAINED {
    auto image = ImageContainer::load(path, assumedColorProfile, assumeSRGB, error);
    if (image == nullptr) {
        return nullptr;
    }
    
    // Create an editor
    auto editor = ImageEditor::create(image);
    
    // Clean up
    ImageContainerRelease(image);
    
    return editor;
}


ImageEditor* fn_nullable ImageEditor::load(const char* fn_nullable buffer fn_noescape, long bufferSize, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB, ImageToolsError* fn_nullable error fn_noescape) SWIFT_RETURNS_RETAINED {
    auto image = ImageContainer::load(buffer, bufferSize, assumedColorProfile, assumeSRGB, error);
    if (image == nullptr) {
        return nullptr;
    }
    
    // Create an editor
    auto editor = ImageEditor::create(image);
    
    // Clean up
    ImageContainerRelease(image);
    
    return editor;
}


void ImageEditor::edit(ImageContainer* fn_nonnull image) {
    if (_image == image) {
        return;
    }
    
    ImageContainerRelease(_image);
    _image = image->copy();
}


void ImageEditor::editConsuming(ImageContainer* fn_nonnull image) {
    if (_image == image) {
        return;
    }
    
    ImageContainerRelease(_image);
    _image = image;
}


void ImageEditor::edit(ImageEditor* fn_nonnull editor) {
    // Same editor
    if (this == editor) {
        return;
    }
    
    edit(editor->_image);
}


ImageContainer* fn_nonnull ImageEditor::getImageCopy() {
    return _image->copy();
}


long ImageEditor::getWidth() {
    if (_image) {
        return _image->_width;
    }
    
    return 0;
}


long ImageEditor::getHeight() {
    return _image->_height;
}


long ImageEditor::getDepth() {
    return _image->_depth;
}


bool ImageEditor::getSRGB() const {
    return _image->getSRGB();
}


bool ImageEditor::getHDR() const {
    return _image->getHDR();
}


bool ImageEditor::getLinear() SWIFT_COMPUTED_PROPERTY {
    return _image->getLinear();
}


ImageColorDescription ImageEditor::getColorDescription() const {
    return _image->getColorDescription();
}


bool ImageEditor::assignColorDescription(ImageColorDescription description) {
    auto color = ImageColorDescription::fromCICP(static_cast<int>(description.transferFunction), static_cast<int>(description.primaries));
    if (color.transferFunction != description.transferFunction || color.primaries != description.primaries) {
        return false;
    }
    if (color.transferFunction == ImageTransferFunction::linear || color.transferFunction == ImageTransferFunction::unspecified) {
        color.hdr = description.hdr;
    }
    else if (description.hdr && color.hdr == false) {
        return false;
    }
    auto previous = getColorDescription();
    if (previous.transferFunction != color.transferFunction || previous.primaries != color.primaries || previous.hdr != color.hdr) {
        _image->_assignColorProfile(nullptr);
        _image->_colorDescription = color;
    }
    return true;
}


ImagePixelFormat ImageEditor::getPixelFormat() SWIFT_COMPUTED_PROPERTY {
    return _image->_pixelFormat;
}


void ImageEditor::setComponentType(PixelComponentType componentType) {
    _image->_setComponentType(componentType);
}


bool ImageEditor::setNumComponents(long numComponents, float fill, ImageToolsError* fn_nullable error fn_noescape) {
    return _image->_setNumComponents(numComponents, fill, error);
}


ImagePixel ImageEditor::getPixel(long x, long y, long z) {
    return _image->getPixel(x, y, z);
}


void ImageEditor::setPixel(ImagePixel pixel, long x, long y, long z) {
    _image->_setPixel(pixel, x, y, z);
}


bool ImageEditor::checkIfFlatColor(long channel, float* fn_nullable outColor fn_noescape) {
    return _image->checkIfFlatColor(channel, outColor);
}


ImageContainer* fn_nullable ImageEditor::extractImageChannel(long channel) SWIFT_RETURNS_RETAINED {
    return _image->extractImageChannel(channel);
}

ImageEditor* fn_nullable ImageEditor::extractEditorChannel(long channel) SWIFT_RETURNS_RETAINED {
    auto image = _image->extractImageChannel(channel);
    if (image) {
        return new ImageEditor(image);
    }
    
    return nullptr;
}


bool ImageEditor::flipChannel(long channelIndex, ImageToolsError* fn_nullable error fn_noescape) {
    return _image->_flipChannel(channelIndex, error);
}


bool ImageEditor::setChannel(long channelIndex, ImageContainer* fn_nonnull sourceImage fn_noescape, long sourceChannelIndex, ImageToolsError* fn_nullable error fn_noescape) {
    if (sourceImage == nullptr) {
        ImageToolsError::set(error, "Source image is not set");
        return false;
    }
    
    return _image->_setChannel(channelIndex, sourceImage, sourceChannelIndex, error);
}


bool ImageEditor::setChannel(long channelIndex, ImageEditor* fn_nonnull sourceEditor fn_noescape, long sourceChannelIndex, ImageToolsError* fn_nullable error fn_noescape) {
    if (sourceEditor == nullptr || sourceEditor->_image == nullptr) {
        ImageToolsError::set(error, "Source image is not set");
        return false;
    }
    
    return _image->_setChannel(channelIndex, sourceEditor->_image, sourceChannelIndex, error);
}


LCMSColorProfile* fn_nullable ImageEditor::getColorProfile() SWIFT_COMPUTED_PROPERTY {
    return _image->_colorProfile;
}


void ImageEditor::setColorProfile(LCMSColorProfile* fn_nullable colorProfile) SWIFT_COMPUTED_PROPERTY {
    _image->_assignColorProfile(colorProfile);
}


bool ImageEditor::convertColorProfile(LCMSColorProfile* fn_nullable colorProfile) {
    return _image->_convertColorProfile(colorProfile);
}


long ImageEditor::calculateMipLevelCount() {
    return _image->calculateMipLevelCount();
}


void ImageEditor::resample(ResamplingAlgorithm algorithm, float quality, long width, long height, long depth, bool renormalize, void* fn_nullable userInfo fn_noescape, ImageToolsProgressCallback fn_nullable progressCallback fn_noescape) {
    _image->_resample(algorithm, quality, width, height, depth, renormalize, userInfo, progressCallback);
}


void ImageEditor::downsample(ResamplingAlgorithm algorithm, float quality, bool renormalize, void* fn_nullable userInfo fn_noescape, ImageToolsProgressCallback fn_nullable progressCallback fn_noescape) {
    _image->_resample(algorithm, quality, _image->_width / 2, _image->_height / 2, _image->_depth / 2, renormalize, userInfo, progressCallback);
}


void ImageEditor::sRGBToLinear(bool preserveAlpha) {
    _image->_sRGBToLinear(preserveAlpha);
}

void ImageEditor::linearToSRGB(bool preserveAlpha) {
    _image->_linearToSRGB(preserveAlpha);
}

void ImageEditor::linearToUInt8sRGB(bool preserveAlpha) {
    _image->_linearToUInt8sRGB(preserveAlpha);
}


FN_IMPLEMENT_SWIFT_INTERFACE1(ImageEditor)
