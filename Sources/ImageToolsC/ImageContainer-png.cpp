//
//  ImageContainer-png.cpp
//  ImageTools
//
//  Created by Evgenij Lutz on 15.12.26.
//

#define _LIBCPP_REMOVE_TRANSITIVE_INCLUDES
#include <ImageToolsC/ImageContainer.hpp>
#include <ImageToolsC/ImagePixel.hpp>
#include "sRGB/UInt8SRGBTable.hpp"
#include "Threading.hpp"
#include "PixelInfo.hpp"
#include <LibPNGC/LibPNGC.hpp>
#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>


ImageContainer* fn_nullable ImageContainer::_tryLoadPNG(const _LoadInfo& info fn_noescape) SWIFT_RETURNS_RETAINED {
    auto isPng = info.usePath ? PNGImage::checkIfPNG(info.path) : PNGImage::checkIfPNG(info.buffer, info.bufferSize);
    if (isPng == false) {
        return nullptr;
    }
    
    auto png = info.usePath ? PNGImage::open(info.path) : PNGImage::open(info.buffer, info.bufferSize);
    if (png == nullptr) {
        return nullptr;
    }
    
    
    auto sRGB = png->getIsSRGB();
    
    auto numComponents = png->getNumComponents();
    auto bitsPerComponent = png->getBitsPerComponent();
    if (bitsPerComponent % 8 != 0) {
        printf("Unsupported bits per component: %ld\n", bitsPerComponent);
        PNGImageRelease(png);
        return nullptr;
    }
    
    auto componentSize = bitsPerComponent / 8;
    
    auto pixelComponentType = PixelComponentType::uint8;
    switch (componentSize) {
        case 1:
            pixelComponentType = PixelComponentType::uint8;
            break;
            
        case 2:
            pixelComponentType = PixelComponentType::float16;
            break;
            
        default:
            printf("Unsupported component size: %ld\n", componentSize);
            PNGImageRelease(png);
            return nullptr;
    }
    
    auto pixelFormat = ImagePixelFormat(pixelComponentType, numComponents);
    
    // Copy iCC profile data
    LCMSColorProfile* fn_nullable colorProfile = nullptr;
    long iccProfileDataLength = png->getICCPDataLength();
    if (iccProfileDataLength) {
        colorProfile = LCMSColorProfile::create(png->getICCPData(), iccProfileDataLength);
        
        // Check the sRGB setting
        auto colorProfileIsSRGB = colorProfile->checkIsSRGB();
        if (sRGB) {
            if (colorProfileIsSRGB) {
                printf("✅ PNG file is saying that its colour profile IS sRGB, LCMSColorProfile tells the same\n");
            }
            else {
                printf("⚠️ PNG file is saying that its colour profile IS sRGB, LCMSColorProfile tells the opposite\n");
            }
        }
        else {
            if (colorProfileIsSRGB) {
                printf("⚠️ PNG file is saying that its colour profile IS NOT sRGB, LCMSColorProfile tells the opposite\n");
            }
            else {
                printf("✅ PNG file is saying that its colour profile IS NOT sRGB, LCMSColorProfile tells the same\n");
            }
        }
    }
    
    
    // Get image dimensions
    auto width = png->getWidth();
    auto height = png->getHeight();
    auto depth = 1;
    
    
    // Transfer image contents and colour profile ownership if it's a uint8 image
    if (componentSize == 1) {
        auto contents = PNGImage::Unsafe::transferContentsOwnership(png);
        
        // Clean up
        PNGImageRelease(png);
        
        return new ImageContainer(pixelFormat, colorProfile, sRGB, false, static_cast<std::byte*>(contents), width, height, depth);
    }
    
    
    // Copy and convert image data
    auto contents = std::malloc(width * height * numComponents * componentSize);
    auto uint16Contents = reinterpret_cast<_Float16*>(contents);
    std::memset(contents, 0xff, width * height * numComponents * componentSize);
    
    auto pngContents = png->getContents();
    auto pngUint16Contents = reinterpret_cast<const PixelInfo<uint16_t, float>*>(pngContents);
    
#if 1
    if (componentSize == 2) {
        auto rowComponents = width * numComponents;
        CONCURRENT_LOOP_START(0, height, y) {
            auto index = y * rowComponents;
            auto color = uint16Contents + index;
            auto pngColor = pngUint16Contents + index;
            for (auto x = 0; x < rowComponents; x++) {
                color[x] = pngColor[x].convert(false);
            }
        } CONCURRENT_LOOP_END
    }
#else
    auto uint8Contents = reinterpret_cast<uint8_t*>(contents);
    auto pngUint8Contents = reinterpret_cast<const uint8_t*>(pngContents);
    for (auto y = 0; y < height; y++) {
        for (auto x = 0; x < width; x++) {
            auto index = (y * width + x) * numComponents;
            switch (componentSize) {
                case 1: {
                    auto color = uint8Contents + index;
                    auto pngColor = pngUint8Contents + index;
                    for (auto i = 0; i < numComponents; i++) {
                        color[i] = pngColor[i];
                    }
                    break;
                }
                    
                case 2: {
                    auto color = uint16Contents + index;
                    auto pngColor = pngUint16Contents + index;
                    for (auto i = 0; i < numComponents; i++) {
                        color[i] = pngColor[i].convert(false);
                    }
                    break;
                }
                    
                default:
                    break;
            }
        }
    }
#endif
    
    // Clean up
    PNGImageRelease(png);
    
    return new ImageContainer(pixelFormat, colorProfile, sRGB, false, static_cast<std::byte*>(contents), width, height, depth);
}


bool ImageContainer::exportPNG(
    void* fn_nullable * fn_nonnull outContents,
    long* fn_nonnull outSize,
    float compressionLevel,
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
    if (_hdr) {
        return fail("Convert the HDR image to SDR before exporting PNG");
    }
    auto type = _pixelFormat.componentType;
    if (type != PixelComponentType::uint8 && type != PixelComponentType::float16 && type != PixelComponentType::float32) {
        return fail("Unsupported PNG component type");
    }

    // The source is at least as large as the encoded pixel layout, including for Float32 input.
    if (_width > LONG_MAX / _pixelFormat.getSize() / _height) {
        return fail("Image is too large for PNG export");
    }

    // Packed bytes already match PNG's 8-bit layout. Keep the source untouched when converting floating-point samples.
    auto pixels = _contents;
    std::unique_ptr<void, decltype(&std::free)> converted(nullptr, std::free);
    if (type != PixelComponentType::uint8) {
        auto count = _width * _height * channels;
        converted.reset(std::malloc(count * sizeof(uint16_t)));
        if (converted == nullptr) {
            return fail("Could not allocate PNG conversion buffer");
        }
        pixels = static_cast<std::byte*>(converted.get());

        // Clamp before rounding, mapping NaN to zero. Write the high byte first as required by PNG, independent of host byte order.
        for (long i = 0; i < count; i++) {
            float value = type == PixelComponentType::float16 ? static_cast<float>(reinterpret_cast<const _Float16*>(_contents)[i]) : reinterpret_cast<const float*>(_contents)[i];
            auto sample = static_cast<uint16_t>(std::round(std::fmin(1.0f, std::fmax(0.0f, value)) * 65535.0f));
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
        channels, type == PixelComponentType::uint8 ? 8 : 16,
        _sRGB && profile == nullptr, getLinear() ? 1.0f : -1.0f,
        profile, false, profileSize
    );
    if (image == nullptr) {
        return fail("Could not create PNG image");
    }

    // Compression affects encoding effort and file size only. The writer transfers its malloc buffer to the caller on success.
    compressionLevel = std::isnan(compressionLevel) ? 0.5f : std::clamp(compressionLevel, 0.0f, 1.0f);
    auto result = image->write(outContents, outSize, compressionLevel);
    PNGImageRelease(image);
    if (result != 0) {
        return fail("Could not encode PNG image");
    }
    return true;
}


bool ImageContainer::exportPNG(
    const char* fn_nonnull path,
    float compressionLevel,
    ImageToolsError* fn_nullable error fn_noescape
) {
    // Finish encoding before opening the destination so encoding failures leave existing files intact.
    void* contents = nullptr;
    long size = 0;
    if (exportPNG(&contents, &size, compressionLevel, error) == false) {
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
