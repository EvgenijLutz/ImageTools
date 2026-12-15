//
//  ImageContainer-png.cpp
//  ImageTools
//
//  Created by Evgenij Lutz on 15.12.26.
//

#define _LIBCPP_REMOVE_TRANSITIVE_INCLUDES
#include <ImageToolsC/ImageContainer.hpp>
#include <LibPNGC/LibPNGC.hpp>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>


ImageContainer* fn_nullable ImageContainer::_tryLoadPNG(const _LoadInfo& info fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB) SWIFT_RETURNS_RETAINED {
    auto isPng = info.usePath ? PNGImage::checkIfPNG(info.path) : PNGImage::checkIfPNG(info.buffer, info.bufferSize);
    if (isPng == false) {
        return nullptr;
    }
    
    auto png = info.usePath ? PNGImage::open(info.path) : PNGImage::open(info.buffer, info.bufferSize);
    if (png == nullptr) {
        return nullptr;
    }
    
    
    auto width = png->getWidth();
    auto height = png->getHeight();
    auto channels = png->getNumComponents();
    auto bits = png->getBitsPerComponent();
    if (width <= 0 || height <= 0 || channels < 1 || channels > 4 || (bits != 8 && bits != 16) || width > LONG_MAX / height / channels / 4) {
        PNGImageRelease(png);
        return nullptr;
    }

    // Prefer a supported cICP description over ICC, sRGB and gamma. Caller assumptions only apply to untagged pixels.
    auto infoCodes = png->getColorInfo();
    auto color = ImageColorDescription::fromCICP(infoCodes.transfer, infoCodes.primaries);
    LCMSColorProfile* profile = nullptr;
    if (color.transferFunction == ImageTransferFunction::unspecified) {
        if (png->getICCPDataLength() > 0) {
            profile = LCMSColorProfile::create(png->getICCPData(), png->getICCPDataLength());
            color = ImageColorDescription::fromProfile(profile, false);
        }
        else if (png->getIsSRGB()) {
            color = ImageColorDescription::fromProfile(nullptr, true);
        }
        else if (png->getGamma() > 0) {
            if (std::abs(png->getGamma() - 1.0f) < 0.00001f) {
                color.transferFunction = ImageTransferFunction::linear;
            }
        }
        else if (infoCodes.transfer == 0) {
            profile = LCMSColorProfileRetain(assumedColorProfile);
            color = ImageColorDescription::fromProfile(profile, assumeSRGB);
        }
    }

    auto format = ImagePixelFormat(bits == 8 ? PixelComponentType::uint8 : PixelComponentType::float32, channels);
    std::byte* contents = nullptr;
    if (bits == 8) {
        contents = static_cast<std::byte*>(PNGImage::Unsafe::transferContentsOwnership(png));
    }
    else {
        // libpng returns network-order samples. Float32 retains every 16-bit code value through normalization.
        auto count = width * height * channels;
        auto samples = static_cast<float*>(std::malloc(count * sizeof(float)));
        if (samples == nullptr) {
            PNGImageRelease(png);
            LCMSColorProfileRelease(profile);
            return nullptr;
        }
        auto bytes = reinterpret_cast<const uint8_t*>(png->getContents());
        for (long i = 0; i < count; i++) {
            samples[i] = ((bytes[2 * i] << 8) | bytes[2 * i + 1]) / 65535.0f;
        }
        contents = reinterpret_cast<std::byte*>(samples);
    }
    PNGImageRelease(png);
    return new ImageContainer(format, profile, color, contents, width, height, 1);
}


bool ImageContainer::exportPNG(
    void* fn_nullable * fn_nonnull outContents,
    long* fn_nonnull outSize,
    float compressionLevel,
    const HDRExportOptions* fn_nullable hdrOptions,
    ImageToolsError* fn_nullable error fn_noescape
) {
    *outContents = nullptr;
    *outSize = 0;
    auto fail = [error](const char* message) {
        ImageToolsError::set(error, message);
        return false;
    };

    // PNG dimensions are limited to 31 bits. A single PNG cannot represent a volume.
    auto channels = _pixelFormat.numComponents;
    if (_contents == nullptr || _width <= 0 || _width > INT32_MAX || _height <= 0 || _height > INT32_MAX || _depth != 1 || channels < 1 || channels > 4) {
        return fail("PNG requires a nonempty 2D image with one to four channels");
    }
    ImageColorDescription color;
    if (_resolveExportColor(hdrOptions, color, error) == false) {
        return false;
    }
    auto type = _pixelFormat.componentType;
    if (type != PixelComponentType::uint8 && type != PixelComponentType::float16 && type != PixelComponentType::float32) {
        return fail("Unsupported PNG component type");
    }

    // HDR always uses 16-bit output, even for an 8-bit source.
    auto wide = getHDR() || type != PixelComponentType::uint8;
    if (_width > LONG_MAX / _pixelFormat.getSize() / _height || _width > LONG_MAX / channels / 2 / _height) {
        return fail("Image is too large for PNG export");
    }

    // Packed bytes already match PNG's 8-bit layout. Keep the source untouched when converting floating-point samples.
    auto pixels = _contents;
    std::unique_ptr<void, decltype(&std::free)> converted(nullptr, std::free);
    if (wide) {
        auto count = _width * _height * channels;
        converted.reset(std::malloc(count * sizeof(uint16_t)));
        if (converted == nullptr) {
            return fail("Could not allocate PNG conversion buffer");
        }
        pixels = static_cast<std::byte*>(converted.get());

        // Clamp before rounding, mapping NaN to zero. Write the high byte first as required by PNG, independent of host byte order.
        for (long i = 0; i < count; i++) {
            auto sample = _exportSample(i, 65535, hdrOptions);
            pixels[2 * i] = static_cast<std::byte>(sample >> 8);
            pixels[2 * i + 1] = static_cast<std::byte>(sample & 0xff);
        }
    }

    // PNGImage borrows both buffers for this synchronous write. Prefer an embedded profile over the generic sRGB chunk.
    auto profileSize = _colorProfile ? _colorProfile->getSize() : 0;
    if (_colorProfile && (profileSize <= 0 || profileSize > INT32_MAX)) {
        return fail("Invalid PNG color profile size");
    }
    auto profile = _colorProfile ? const_cast<char*>(_colorProfile->getData()) : nullptr;
    auto image = PNGImage::createTransferring(
        pixels, false,
        _width, _height,
        channels, wide ? 16 : 8,
        getSRGB() && profile == nullptr, getLinear() ? 1.0f : -1.0f,
        profile, false, profileSize
    );
    if (image == nullptr) {
        return fail("Could not create PNG image");
    }

    // Compression affects encoding effort and file size only. The writer transfers its malloc buffer to the caller on success.
    compressionLevel = std::isnan(compressionLevel) ? 0.5f : std::clamp(compressionLevel, 0.0f, 1.0f);
    PNGColorInfo codes{};
    if (color.hdr || (profile == nullptr && getSRGB() == false && color.transferFunction != ImageTransferFunction::unspecified && color.primaries != ImageColorPrimaries::unspecified)) {
        codes.primaries = static_cast<unsigned char>(color.primaries);
        codes.transfer = static_cast<unsigned char>(color.transferFunction);
    }
    auto result = image->write(outContents, outSize, compressionLevel, codes);
    PNGImageRelease(image);
    if (result != 0) {
        return fail("Could not encode PNG image");
    }
    return true;
}


bool ImageContainer::exportPNG(
    const char* fn_nonnull path,
    float compressionLevel,
    const HDRExportOptions* fn_nullable hdrOptions,
    ImageToolsError* fn_nullable error fn_noescape
) {
    // Finish encoding before opening the destination so encoding failures leave existing files intact.
    void* contents = nullptr;
    long size = 0;
    if (exportPNG(&contents, &size, compressionLevel, hdrOptions, error) == false) {
        return false;
    }
    auto buffer = std::unique_ptr<void, decltype(&std::free)>(contents, std::free);
    auto file = std::fopen(path, "wb");
    if (file == nullptr) {
        ImageToolsError::set(error, "Could not open PNG file for writing");
        return false;
    }

    // Closing flushes buffered writes and can reveal a delayed I/O failure.
    auto written = std::fwrite(buffer.get(), 1, size, file);
    if (std::fclose(file) != 0 || written != static_cast<size_t>(size)) {
        ImageToolsError::set(error, "Could not finish writing PNG file");
        return false;
    }
    return true;
}
