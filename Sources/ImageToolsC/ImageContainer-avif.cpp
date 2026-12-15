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


bool ImageContainer::exportAVIF(
    void* fn_nullable * fn_nonnull outContents,
    long* fn_nonnull outSize,
    float quality,
    AVIFTransfer transfer,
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

    // The container records HDR without distinguishing PQ from HLG. Only the caller knows which transfer function the samples use.
    if ((_hdr && transfer != AVIFTransfer::pq && transfer != AVIFTransfer::hlg) || (_hdr == false && transfer != AVIFTransfer::automatic)) {
        return fail("Specify PQ or HLG for HDR images and automatic for SDR images");
    }

    // libavif uses a 32-bit packed stride. Check both the source and converted image sizes before multiplying by height.
    auto floating = type != PixelComponentType::uint8;
    auto rowBytes = static_cast<uint64_t>(_width) * channels * (floating ? 2 : 1);
    auto sourceStride = static_cast<uint64_t>(_width) * _pixelFormat.getSize();
    if (rowBytes > UINT32_MAX || static_cast<uint64_t>(_height) > LONG_MAX / sourceStride) {
        return fail("Image is too large for AVIF export");
    }

    // Grayscale needs only a luma plane. For color, 4:4:4 keeps chroma at full resolution. libavif stores alpha separately in either case.
    auto format = channels <= 2 ? AVIF_PIXEL_FORMAT_YUV400 : AVIF_PIXEL_FORMAT_YUV444;
    auto image = std::unique_ptr<avifImage, decltype(&avifImageDestroy)>(avifImageCreate(static_cast<uint32_t>(_width), static_cast<uint32_t>(_height), floating ? 12 : 8, format), avifImageDestroy);
    if (image == nullptr) {
        return fail("Could not allocate AVIF image");
    }

    // Preserve the profile and describe the existing samples without applying a second transfer function.
    if (_colorProfile) {
        auto size = _colorProfile->getSize();
        if (size <= 0 || avifImageSetProfileICC(image.get(), reinterpret_cast<const uint8_t*>(_colorProfile->getData()), size) != AVIF_RESULT_OK) {
            return fail("Could not embed AVIF color profile");
        }
    }
    if (_hdr) {
        image->transferCharacteristics = transfer == AVIFTransfer::pq ? AVIF_TRANSFER_CHARACTERISTICS_PQ : AVIF_TRANSFER_CHARACTERISTICS_HLG;
    }
    else if (_sRGB) {
        image->colorPrimaries = AVIF_COLOR_PRIMARIES_BT709;
        image->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_SRGB;
    }
    else if (_colorProfile == nullptr) {
        image->transferCharacteristics = AVIF_TRANSFER_CHARACTERISTICS_LINEAR;
    }

    // These coefficients control RGB-to-YUV conversion independently of the transfer function above.
    image->matrixCoefficients = AVIF_MATRIX_COEFFICIENTS_BT709;

    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, image.get());
    constexpr avifRGBFormat formats[] = { AVIF_RGB_FORMAT_GRAY, AVIF_RGB_FORMAT_GRAYA, AVIF_RGB_FORMAT_RGB, AVIF_RGB_FORMAT_RGBA };
    rgb.format = formats[channels - 1];
    rgb.rowBytes = static_cast<uint32_t>(rowBytes);
    rgb.pixels = reinterpret_cast<uint8_t*>(_contents);

    // Reuse packed 8-bit pixels directly. Quantize floating-point samples into native-endian 12-bit values in 16-bit slots.
    std::unique_ptr<void, decltype(&std::free)> converted(nullptr, std::free);
    if (floating) {
        converted.reset(std::malloc(rowBytes * _height));
        if (converted == nullptr) {
            return fail("Could not allocate AVIF conversion buffer");
        }
        auto samples = static_cast<uint16_t*>(converted.get());
        auto count = rowBytes * _height / sizeof(uint16_t);
        for (size_t i = 0; i < count; i++) {
            float value = type == PixelComponentType::float16 ? static_cast<float>(reinterpret_cast<const _Float16*>(_contents)[i]) : reinterpret_cast<const float*>(_contents)[i];
            samples[i] = static_cast<uint16_t>(std::round(std::fmin(1.0f, std::fmax(0.0f, value)) * 4095.0f));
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
    AVIFTransfer transfer,
    ImageToolsError* fn_nullable error fn_noescape
) {
    // Finish encoding before opening the destination so encoding failures leave existing files intact.
    void* contents = nullptr;
    long size = 0;
    if (exportAVIF(&contents, &size, quality, transfer, error) == false) {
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
