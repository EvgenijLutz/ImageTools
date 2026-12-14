//
//  ImageContainer-avif.cpp
//  ImageTools
//
//  Created by Evgenij Lutz on 14.12.26.
//

#include <ImageToolsC/ImageContainer.hpp>
#include <avif/avif.h>
#include <LCMS2C/ColorProfile.hpp>
#include <lcms2.h>
#include <climits>
#include <cstdlib>
#include <memory>


ImageContainer* fn_nullable ImageContainer::_tryLoadAVIF(const _LoadInfo& info fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB) SWIFT_RETURNS_RETAINED {
    auto decoder = std::unique_ptr<avifDecoder, decltype(&avifDecoderDestroy)>(avifDecoderCreate(), avifDecoderDestroy);
    if (decoder == nullptr || (info.usePath == false && info.bufferSize <= 0)) {
        return nullptr;
    }

    auto result = info.usePath ? avifDecoderSetIOFile(decoder.get(), info.path) : avifDecoderSetIOMemory(decoder.get(), static_cast<const uint8_t*>(info.buffer), info.bufferSize);

    // ImageContainer holds one image, so decode only the first frame of an AVIF sequence.
    if (result != AVIF_RESULT_OK || avifDecoderParse(decoder.get()) != AVIF_RESULT_OK || avifDecoderNextImage(decoder.get()) != AVIF_RESULT_OK) {
        return nullptr;
    }

    auto image = decoder->image;
    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, image);
    if (image->yuvFormat == AVIF_PIXEL_FORMAT_YUV400) {
        rgb.format = image->alphaPlane ? AVIF_RGB_FORMAT_GRAYA : AVIF_RGB_FORMAT_GRAY;
    }
    else {
        rgb.format = image->alphaPlane ? AVIF_RGB_FORMAT_RGBA : AVIF_RGB_FORMAT_RGB;
    }

    // Ask libavif to convert 10- and 12-bit samples directly to half-float components.
    rgb.isFloat = image->depth > 8;
    rgb.depth = rgb.isFloat ? 16 : 8;
    rgb.alphaPremultiplied = AVIF_FALSE;

    auto pixelFormat = ImagePixelFormat(rgb.isFloat ? PixelComponentType::float16 : PixelComponentType::uint8, avifRGBFormatChannelCount(rgb.format));
    auto rowBytes = static_cast<uint64_t>(rgb.width) * pixelFormat.getSize();

    // The packed stride must fit libavif's uint32_t field and the total size must fit ImageContainer's long byte count.
    if (rowBytes == 0 || rowBytes > UINT32_MAX || rgb.height == 0 || rgb.height > LONG_MAX / rowBytes) {
        return nullptr;
    }
    rgb.rowBytes = static_cast<uint32_t>(rowBytes);
    auto contents = std::unique_ptr<void, decltype(&std::free)>(std::malloc(rowBytes * rgb.height), std::free);
    if (contents == nullptr) {
        return nullptr;
    }

    // Convert directly into the buffer that ImageContainer will own.
    rgb.pixels = static_cast<uint8_t*>(contents.get());
    if (avifImageYUVToRGB(image, &rgb) != AVIF_RESULT_OK) {
        return nullptr;
    }

    auto transfer = image->transferCharacteristics;
    auto primaries = image->colorPrimaries;
    bool hdr = transfer == AVIF_TRANSFER_CHARACTERISTICS_PQ || transfer == AVIF_TRANSFER_CHARACTERISTICS_HLG;
    bool sRGB = assumeSRGB;
    LCMSColorProfile* colorProfile = nullptr;

    // Validate the embedded ICC profile before copying it out of the decoder.
    if (image->icc.size && image->icc.size <= UINT32_MAX && image->icc.size <= LONG_MAX) {
        auto profile = cmsOpenProfileFromMem(image->icc.data, static_cast<cmsUInt32Number>(image->icc.size));
        if (profile) {
            cmsCloseProfile(profile);
            colorProfile = LCMSColorProfile::create(image->icc.data, static_cast<long>(image->icc.size));
            sRGB = colorProfile->checkIsSRGB();
        }
    }

    // Without a usable ICC profile, use the AVIF color metadata to identify or rule out sRGB. Inconclusive metadata falls back to the caller's assumptions.
    if (colorProfile == nullptr) {
        if ((transfer != AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED && transfer != AVIF_TRANSFER_CHARACTERISTICS_SRGB) ||
            (primaries != AVIF_COLOR_PRIMARIES_UNSPECIFIED && primaries != AVIF_COLOR_PRIMARIES_BT709)) {
            sRGB = false;
        }
        else if (transfer == AVIF_TRANSFER_CHARACTERISTICS_SRGB && primaries == AVIF_COLOR_PRIMARIES_BT709) {
            sRGB = true;
        }
        else {
            colorProfile = LCMSColorProfileRetain(assumedColorProfile);
        }
    }

    return new ImageContainer(pixelFormat, colorProfile, sRGB, hdr, static_cast<std::byte*>(contents.release()), rgb.width, rgb.height, 1);
}
