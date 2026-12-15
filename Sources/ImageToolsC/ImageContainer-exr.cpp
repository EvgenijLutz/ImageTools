//
//  ImageContainer-exr.cpp
//  ImageTools
//
//  Created by Evgenij Lutz on 15.12.26.
//

#define _LIBCPP_REMOVE_TRANSITIVE_INCLUDES
#include <ImageToolsC/ImageContainer.hpp>
#include "tinyexr/tinyexr.h"
#include <cstdio>


ImageContainer* fn_nullable ImageContainer::_tryLoadOpenEXR(const _LoadInfo& info fn_noescape) SWIFT_RETURNS_RETAINED {
    auto path = info.path;
    auto buffer = reinterpret_cast<const unsigned char*>(info.buffer);
    auto bufferSize = info.bufferSize;
    
    // Check if it's an EXR file
    auto isEXRResult = info.usePath ? IsEXR(path) : IsEXRFromMemory(buffer, bufferSize);
    if (isEXRResult != TINYEXR_SUCCESS) {
        return nullptr;
    }
    
    // Get EXR version
    EXRVersion version;
    auto result = info.usePath ? ParseEXRVersionFromFile(&version, path) : ParseEXRVersionFromMemory(&version, buffer, bufferSize);
    if (result != TINYEXR_SUCCESS) {
        printf("Could not parse EXR version\n");
        return nullptr;
    }
    
    // Get EXR header
    EXRHeader header{};
    const char* err = nullptr;
    result = info.usePath ? ParseEXRHeaderFromFile(&header, &version, path, &err) : ParseEXRHeaderFromMemory(&header, &version, buffer, bufferSize, &err);
    if (result != TINYEXR_SUCCESS) {
        if (err) {
            fprintf(stderr, "ERR : %s\n", err);
            FreeEXRErrorMessage(err);
        }
        return nullptr;
    }
    
    // Read the file
    // width * height * RGBA
    float* exrContents = nullptr;
    int width = 0;
    int height = 0;
    int depth = 1;
    result = info.usePath ? LoadEXR(&exrContents, &width, &height, path, &err) : LoadEXRFromMemory(&exrContents, &width, &height, buffer, bufferSize, &err);
    if (result != TINYEXR_SUCCESS) {
        if (err) {
            fprintf(stderr, "ERR : %s\n", err);
            FreeEXRErrorMessage(err);
        }
        FreeEXRHeader(&header);
        return nullptr;
    }

    // OpenEXR stores eight little-endian xy coordinates (red, green, blue and white). Only identify known D65 gamuts.
    auto primaries = ImageColorPrimaries::unspecified;
    for (int i = 0; i < header.num_custom_attributes; i++) {
        const auto& attribute = header.custom_attributes[i];
        if (std::strcmp(attribute.name, "chromaticities") != 0 || attribute.size != 8 * sizeof(float) || attribute.value == nullptr) {
            continue;
        }
        float xy[8];
        std::memcpy(xy, attribute.value, sizeof(xy));
        auto matches = [&](float rx, float ry, float gx, float gy, float bx, float by) {
            float reference[] = { rx, ry, gx, gy, bx, by, 0.3127f, 0.3290f };
            for (int j = 0; j < 8; j++) {
                if (std::isfinite(xy[j]) == false || std::abs(xy[j] - reference[j]) > 0.001f) {
                    return false;
                }
            }
            return true;
        };
        if (matches(0.64f, 0.33f, 0.30f, 0.60f, 0.15f, 0.06f)) {
            primaries = ImageColorPrimaries::bt709;
        }
        else if (matches(0.68f, 0.32f, 0.265f, 0.69f, 0.15f, 0.06f)) {
            primaries = ImageColorPrimaries::displayP3;
        }
        else if (matches(0.708f, 0.292f, 0.170f, 0.797f, 0.131f, 0.046f)) {
            primaries = ImageColorPrimaries::bt2020;
        }
    }
    FreeEXRHeader(&header);

    // LoadEXR always returns packed RGBA floats, irrespective of the number of source channels.
    auto format = ImagePixelFormat(PixelComponentType::float32, 4);
    return new ImageContainer(format, nullptr, { ImageTransferFunction::linear, primaries, true }, reinterpret_cast<std::byte*>(exrContents), width, height, depth);
}
