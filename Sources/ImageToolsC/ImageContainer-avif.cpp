//
//  ImageContainer-avif.cpp
//  ImageTools
//
//  Created by Evgenij Lutz on 14.12.26.
//

#define _LIBCPP_REMOVE_TRANSITIVE_INCLUDES
#include <ImageToolsC/ImageContainer.hpp>
#include <avif/avif.h>
#include <LCMS2C/ColorProfile.hpp>
#include <lcms2.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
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

    auto color = ImageColorDescription::fromCICP(image->transferCharacteristics, image->colorPrimaries);
    LCMSColorProfile* colorProfile = nullptr;

    // Validate the embedded ICC profile before copying it out of the decoder.
    if (image->icc.size && image->icc.size <= UINT32_MAX && image->icc.size <= LONG_MAX) {
        auto profile = cmsOpenProfileFromMem(image->icc.data, static_cast<cmsUInt32Number>(image->icc.size));
        if (profile) {
            cmsCloseProfile(profile);
            colorProfile = LCMSColorProfile::create(image->icc.data, static_cast<long>(image->icc.size));
        }
    }

    // Never infer linear light merely because a PQ or HLG image lacks an ICC profile.
    if (image->transferCharacteristics == AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED) {
        if (colorProfile == nullptr && image->colorPrimaries == AVIF_COLOR_PRIMARIES_UNSPECIFIED) {
            colorProfile = LCMSColorProfileRetain(assumedColorProfile);
        }
        auto fallback = ImageColorDescription::fromProfile(colorProfile, assumeSRGB);
        color.transferFunction = fallback.transferFunction;
        if (image->colorPrimaries == AVIF_COLOR_PRIMARIES_UNSPECIFIED) {
            color.primaries = fallback.primaries;
        }
    }

    return new ImageContainer(pixelFormat, colorProfile, color, static_cast<std::byte*>(contents.release()), rgb.width, rgb.height, 1);
}


bool ImageContainer::exportAVIF(
    void* fn_nullable * fn_nonnull outContents,
    long* fn_nonnull outSize,
    float quality,
    const HDRExportOptions* fn_nullable hdrOptions,
    ImageToolsError* fn_nullable error fn_noescape
) {
    // Publish the buffer and its size only after encoding succeeds, so every early return leaves both outputs empty.
    *outContents = nullptr;
    *outSize = 0;
    auto fail = [error](const char* message) {
        ImageToolsError::set(error, message);
        return false;
    };

    auto channels = _pixelFormat.numComponents;
    auto type = _pixelFormat.componentType;
    if (_contents == nullptr || _width <= 0 || _width > UINT32_MAX || _height <= 0 || _height > UINT32_MAX || _depth != 1 || channels < 1 || channels > 4) {
        return fail("AVIF requires a nonempty 2D image with one to four channels");
    }
    if (type != PixelComponentType::uint8 && type != PixelComponentType::float16 && type != PixelComponentType::float32) {
        return fail("Unsupported AVIF component type");
    }

    ImageColorDescription color;
    if (_resolveExportColor(hdrOptions, color, error) == false) {
        return false;
    }

    // libavif uses a 32-bit packed stride. Check both the source and converted image sizes before multiplying by height.
    auto wide = getHDR() || type != PixelComponentType::uint8;
    auto rowBytes = static_cast<uint64_t>(_width) * channels * (wide ? 2 : 1);
    auto sourceStride = static_cast<uint64_t>(_width) * _pixelFormat.getSize();
    if (rowBytes > UINT32_MAX || static_cast<uint64_t>(_height) > LONG_MAX / std::max(rowBytes, sourceStride)) {
        return fail("Image is too large for AVIF export");
    }

    // Grayscale needs only a luma plane. For color, 4:4:4 keeps chroma at full resolution. libavif stores alpha separately in either case.
    auto format = channels <= 2 ? AVIF_PIXEL_FORMAT_YUV400 : AVIF_PIXEL_FORMAT_YUV444;
    auto image = std::unique_ptr<avifImage, decltype(&avifImageDestroy)>(avifImageCreate(static_cast<uint32_t>(_width), static_cast<uint32_t>(_height), wide ? 12 : 8, format), avifImageDestroy);
    if (image == nullptr) {
        return fail("Could not allocate AVIF image");
    }

    // Preserve the profile and describe the existing samples without applying a second transfer function.
    if (_colorProfile && getHDR() == false) {
        auto size = _colorProfile->getSize();
        if (size <= 0 || avifImageSetProfileICC(image.get(), reinterpret_cast<const uint8_t*>(_colorProfile->getData()), size) != AVIF_RESULT_OK) {
            return fail("Could not embed AVIF color profile");
        }
    }
    image->colorPrimaries = static_cast<avifColorPrimaries>(color.primaries);
    image->transferCharacteristics = static_cast<avifTransferCharacteristics>(color.transferFunction);

    // Matrix coefficients describe RGB-to-YUV conversion independently of the transfer function.
    image->matrixCoefficients = color.primaries == ImageColorPrimaries::bt2020 ? AVIF_MATRIX_COEFFICIENTS_BT2020_NCL : AVIF_MATRIX_COEFFICIENTS_BT709;

    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, image.get());
    constexpr avifRGBFormat formats[] = { AVIF_RGB_FORMAT_GRAY, AVIF_RGB_FORMAT_GRAYA, AVIF_RGB_FORMAT_RGB, AVIF_RGB_FORMAT_RGBA };
    rgb.format = formats[channels - 1];
    rgb.rowBytes = static_cast<uint32_t>(rowBytes);
    rgb.pixels = reinterpret_cast<uint8_t*>(_contents);

    // Reuse packed 8-bit pixels directly. Quantize HDR and floating-point samples into native-endian 12-bit values in 16-bit slots.
    std::unique_ptr<void, decltype(&std::free)> converted(nullptr, std::free);
    if (wide) {
        converted.reset(std::malloc(rowBytes * _height));
        if (converted == nullptr) {
            return fail("Could not allocate AVIF conversion buffer");
        }
        auto samples = static_cast<uint16_t*>(converted.get());
        auto count = rowBytes * _height / sizeof(uint16_t);
        for (size_t i = 0; i < count; i++) {
            samples[i] = _exportSample(i, 4095, hdrOptions);
        }
        rgb.pixels = static_cast<uint8_t*>(converted.get());
    }
    auto result = avifImageRGBToYUV(image.get(), &rgb);
    if (result != AVIF_RESULT_OK) {
        return fail(avifResultToString(result));
    }

    // The image now owns its YUV and alpha planes, so release the temporary packed pixels before the encoder allocates its working buffers.
    converted.reset();

    auto encoder = std::unique_ptr<avifEncoder, decltype(&avifEncoderDestroy)>(avifEncoderCreate(), avifEncoderDestroy);
    if (encoder == nullptr) {
        return fail("Could not allocate AVIF encoder");
    }

    // Map normalized quality to libavif's integer scale while keeping alpha lossless.
    quality = std::isnan(quality) ? 0.9f : std::clamp(quality, 0.0f, 1.0f);
    encoder->quality = static_cast<int>(std::round(quality * 100.0f));
    encoder->qualityAlpha = AVIF_QUALITY_LOSSLESS;

    // libavif owns its allocation contract. Copy into malloc storage so callers can always use free.
    avifRWData output = AVIF_DATA_EMPTY;
    auto cleanup = std::unique_ptr<avifRWData, decltype(&avifRWDataFree)>(&output, avifRWDataFree);
    result = avifEncoderWrite(encoder.get(), image.get(), &output);
    if (result != AVIF_RESULT_OK) {
        return fail(encoder->diag.error[0] ? encoder->diag.error : avifResultToString(result));
    }
    if (output.size == 0 || output.size > LONG_MAX) {
        return fail("Invalid AVIF output size");
    }
    auto contents = std::malloc(output.size);
    if (contents == nullptr) {
        return fail("Could not allocate AVIF output buffer");
    }
    std::memcpy(contents, output.data, output.size);
    *outContents = contents;
    *outSize = static_cast<long>(output.size);
    return true;
}


bool ImageContainer::exportAVIF(
    const char* fn_nonnull path,
    float quality,
    const HDRExportOptions* fn_nullable hdrOptions,
    ImageToolsError* fn_nullable error fn_noescape
) {
    // Finish encoding before opening the destination so encoding failures leave existing files intact.
    void* contents = nullptr;
    long size = 0;
    if (exportAVIF(&contents, &size, quality, hdrOptions, error) == false) {
        return false;
    }
    auto buffer = std::unique_ptr<void, decltype(&std::free)>(contents, std::free);
    auto file = std::fopen(path, "wb");
    if (file == nullptr) {
        ImageToolsError::set(error, "Could not open AVIF file for writing");
        return false;
    }

    // Closing flushes buffered writes and can reveal a delayed I/O failure.
    auto written = std::fwrite(buffer.get(), 1, size, file);
    if (std::fclose(file) != 0 || written != static_cast<size_t>(size)) {
        ImageToolsError::set(error, "Could not finish writing AVIF file");
        return false;
    }
    return true;
}
