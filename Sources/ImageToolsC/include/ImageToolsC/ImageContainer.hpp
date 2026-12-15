//
//  ImageContainer.hpp
//  ImageToolsC
//
//  Created by Evgenij Lutz on 04.09.25.
//

#pragma once

#include <ImageToolsC/Common.hpp>
#include <ImageToolsC/ImagePixel.hpp>
#include <ImageToolsC/ProgressCallback.hpp>
#include <LibPNGC/LibPNGC.hpp>
#include <LCMS2C/LCMS2C.hpp>
#include <ASTCEncoderC/ASTCEncoderC.hpp>


struct ImageContainerCollection;
class ImageContainer;
class ImageEditor;


enum ImageContainerErrorCode: long {
    fileNotFound,
    other
};


struct ImageContainerError {
    ImageContainerErrorCode code;
    char description[64];
};


/// Transfer function of the input samples. HDR requires explicit PQ or HLG.
enum class AVIFTransfer: long {
    automatic,
    pq,
    hlg
};


enum class ImagePixelChannel: long {
    /// Red.
    r = 0,
    
    /// Green.
    g = 1,
    
    /// Bliue.
    b = 2,
    
    /// Alpha.
    a = 3
};


enum class PixelComponentType: long {
    /// Unsigned 8-bit integer.
    uint8 = 0,
    
    //uint16 = 1,
    //uint32 = 2,
    
    /// Half-precision floating point value.
    float16 = 1,
    
    /// Floating point value.
    float32 = 2
};


/// Returns ``PixelComponentType``'s size in bytes
long getPixelComponentTypeSize(PixelComponentType type);


/// Pixel format.
///
/// Contains information of every channel.
struct ImagePixelFormat {
    /// Component type.
    PixelComponentType componentType;
    
    /// Number of components
    long numComponents;
    
    /// Determines if the last component serves as an alpha channel.
    ///
    /// Usable for color space conversion to determine if the last component should be treated as a regular pixel component value or skipped and leaved as is.
    bool hasAlpha;
    
    ImagePixelFormat(PixelComponentType componentType, long numComponents, bool hasAlpha);
    ImagePixelFormat(PixelComponentType componentType, long numComponents);
    ~ImagePixelFormat();
    
    static const ImagePixelFormat rgba8Unorm;
    
    /// How many bytes does one pixel take.
    long getSize() const SWIFT_COMPUTED_PROPERTY;
    
    /// Component size.
    long getComponentSize() const SWIFT_COMPUTED_PROPERTY;
    
    
    bool operator == (const ImagePixelFormat& other) const;
};


enum class ResamplingAlgorithm: long {
    lanczos = 0
};


#define IMAGE_CONTAINER_COLLECTION_MAX_IMAGES 23

struct ImageContainerCollection final {
private:
    long _numImages;
    ImageContainer* fn_nullable _images[IMAGE_CONTAINER_COLLECTION_MAX_IMAGES];
    
public:
    ImageContainerCollection();
    ImageContainerCollection(const ImageContainerCollection& other);
    ImageContainerCollection(ImageContainerCollection&& other);
    ~ImageContainerCollection();
    
    void add(ImageContainer* fn_nonnull image);
    
    long getNumImages() const SWIFT_COMPUTED_PROPERTY;
    ImageContainer* fn_nonnull get(long index) const SWIFT_RETURNS_UNRETAINED;
};


/// Image container.
///
/// - Note: The public interface is read-only and immutable. You can access the image from any thread
///   unless ownership has been transferred to an ImageEditor through editConsuming or createConsuming. The editor mutates
///   that instance directly, so access to both the editor and the image must stay on the same thread.
class ImageContainer final {
private:
    std::atomic<size_t> _referenceCounter;
    
    ImagePixelFormat _pixelFormat;
    
    /// Colour profile.
    ///
    /// If `null`, then it's assumed that image pixel colours are not bound to a specific colour profile. Useful for non-colour images like normal maps.
    LCMSColorProfile* fn_nullable _colorProfile;
    
    /// Assumption that image's colour profile is sRGB if `_colorProfile` is not set.
    bool _sRGB;
    
    /// Assumption that colour values may exceed standard dynamic range.
    bool _hdr;
    
    // bool _borrowedContents;
    union {
        void* fn_nonnull __contents;
        std::byte* fn_nonnull _contents;
        uint8_t* fn_nonnull _uint8Contents;
        uint16_t* fn_nonnull _uint16Contents;
        _Float16* fn_nonnull _float16Contents;
        float* fn_nonnull _float32Contents;
    };
    long _width;
    long _height;
    long _depth;
    
    
    struct _LoadInfo {
        bool usePath;
        union {
            struct {
                const char* fn_nonnull path;
            };
    
            struct {
                const void* fn_nonnull buffer fn_sized_by(bufferSize);
                long bufferSize;
            };
        };
    };
    
    static ImageContainer* fn_nullable _tryLoadTGA(const _LoadInfo& info fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB) SWIFT_RETURNS_RETAINED;
    static ImageContainer* fn_nullable _tryLoadJPEG(const _LoadInfo& info fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB) SWIFT_RETURNS_RETAINED;
    static ImageContainer* fn_nullable _tryLoadPNG(const _LoadInfo& info fn_noescape) SWIFT_RETURNS_RETAINED;
    static ImageContainer* fn_nullable _tryLoadOpenEXR(const _LoadInfo& info fn_noescape) SWIFT_RETURNS_RETAINED;
    static ImageContainer* fn_nullable _tryLoadAVIF(const _LoadInfo& info fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB) SWIFT_RETURNS_RETAINED;
    static ImageContainer* fn_nullable _load(const _LoadInfo& info fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB, ImageToolsError* fn_nullable error fn_noescape) SWIFT_RETURNS_RETAINED;
    
    
    ImageContainer(ImagePixelFormat pixelFormat, LCMSColorProfile* fn_nullable colorProfile, bool sRGB, bool hdr, std::byte* fn_nonnull contents, long width, long height, long depth);
    ~ImageContainer();
    
    
    friend class ImageEditor;
    FN_FRIEND_SWIFT_INTERFACE(ImageContainer)
    
    
    void _assignColorProfile(LCMSColorProfile* fn_nullable colorProfile);
    bool _convertColorProfile(LCMSColorProfile* fn_nullable colorProfile);
    void _setComponentType(PixelComponentType componentType);
    bool _setNumComponents(long numComponents, float fill, ImageToolsError* fn_nullable error fn_noescape);
    ImagePixel _getPixel(long x, long y, long z, long numComponents, PixelComponentType componentType);
    void _setPixel(ImagePixel pixel, long x, long y, long z, long numComponents, PixelComponentType componentType);
    void _setPixel(ImagePixel pixel, long x, long y, long z);
    bool _flipChannel(long channelIndex, ImageToolsError* fn_nullable error fn_noescape);
    bool _setChannel(long channelIndex, ImageContainer* fn_nonnull sourceImage fn_noescape, long sourceChannelIndex, ImageToolsError* fn_nullable error fn_noescape);
    
    void _resampleLanczos3_uint8(long width, long height, long depth);
    void _resampleLanczos3_half(long width, long height, long depth);
    void _resampleLanczos(float quality, long width, long height, long depth, bool renormalize);
    void _resample(ResamplingAlgorithm algorithm, float quality, long width, long height, long depth, bool renormalize, void* fn_nullable userInfo fn_noescape, ImageToolsProgressCallback fn_nullable progressCallback fn_noescape);
    
    void _sRGBToLinear(bool preserveAlpha);
    void _linearToSRGB(bool preserveAlpha);
    void _sRGBToFloat16Linear(bool preserveAlpha);
    void _linearToUInt8sRGB(bool preserveAlpha);
    
public:
    static ImageContainer* fn_nonnull create(const void* fn_nonnull contents, long width, long height, ImagePixelFormat pixelFormat) SWIFT_RETURNS_RETAINED;
    static ImageContainer* fn_nonnull create(ImagePixelFormat pixelFormat, LCMSColorProfile* fn_nullable colorProfile, bool sRGB, bool hdr, long width, long height, long depth) SWIFT_RETURNS_RETAINED;
    // TODO: Implement conversion from ASTCRawImage or ASTCImage
    //static ImageContainer* fn_nonnull create(ASTCRawImage* fn_nonnull decompressedImage, ImageContainer* fn_nonnull originalImage);
    static ImageContainer* fn_nonnull createRGBA8Unorm(long width, long height) SWIFT_RETURNS_RETAINED;
    
    static ImageContainer* fn_nullable load(const char* fn_nonnull path fn_noescape, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB, ImageToolsError* fn_nullable error fn_noescape = nullptr) SWIFT_NAME(__loadUnsafe(path:_:_:_:)) SWIFT_RETURNS_RETAINED;
    static ImageContainer* fn_nullable load(const void* fn_nonnull buffer fn_noescape, long bufferSize, LCMSColorProfile* fn_nullable assumedColorProfile, bool assumeSRGB, ImageToolsError* fn_nullable error fn_noescape = nullptr) SWIFT_NAME(__loadUnsafe(buffer:size:_:_:_:)) SWIFT_RETURNS_RETAINED;
    

    /// Encodes PNG data. Free the returned buffer with free. On failure, the pointer and size are null and zero.
    /// - Parameter compressionLevel: Clamped to [0, 1] without throwing, from no compression to maximum compression. Defaults to 0.5, also used for NaN. PNG is lossless at every level.
    /// - Returns: False on failure, including unsupported HDR input. Pass an error pointer for details.
    bool exportPNG(
        void* fn_nullable * fn_nonnull outContents,
        long* fn_nonnull outSize,
        float compressionLevel = 0.5f,
        ImageToolsError* fn_nullable error fn_noescape = nullptr
    ) SWIFT_NAME(__exportPNGUnsafe(_:_:compressionLevel:error:)) SWIFT_UNSAFE;


    /// Writes a PNG file to the supplied filesystem path.
    /// - Parameter compressionLevel: Clamped to [0, 1] without throwing, from no compression to maximum compression. Defaults to 0.5, also used for NaN. PNG is lossless at every level.
    /// - Returns: False on failure, including unsupported HDR input. Pass an error pointer for details.
    bool exportPNG(
        const char* fn_nonnull path,
        float compressionLevel = 0.5f,
        ImageToolsError* fn_nullable error fn_noescape = nullptr
    ) SWIFT_NAME(__exportPNGUnsafe(path:compressionLevel:error:)) SWIFT_UNSAFE;


    /// Encodes AVIF data. On success, release outContents with free. On failure, returns false and sets the pointer and size to null and zero.
    /// - Parameter quality: Clamped to [0, 1] without throwing, from lowest to highest quality. Defaults to 0.9, also used for NaN.
    /// - Parameter transfer: Use automatic for SDR or specify PQ or HLG for already encoded HDR samples.
    bool exportAVIF(
        void* fn_nullable * fn_nonnull outContents,
        long* fn_nonnull outSize,
        float quality = 0.9f,
        AVIFTransfer transfer = AVIFTransfer::automatic,
        ImageToolsError* fn_nullable error fn_noescape = nullptr
    ) SWIFT_NAME(__exportAVIFUnsafe(_:_:quality:transfer:error:)) SWIFT_UNSAFE;


    /// Writes an AVIF file and returns false on failure.
    /// - Parameter quality: Clamped to [0, 1] without throwing, from lowest to highest quality. Defaults to 0.9, also used for NaN.
    /// - Parameter transfer: Use automatic for SDR or specify PQ or HLG for already encoded HDR samples.
    bool exportAVIF(
        const char* fn_nonnull path,
        float quality = 0.9f,
        AVIFTransfer transfer = AVIFTransfer::automatic,
        ImageToolsError* fn_nullable error fn_noescape = nullptr
    ) SWIFT_NAME(__exportAVIFUnsafe(path:quality:transfer:error:)) SWIFT_UNSAFE;
    
    ImagePixelFormat getPixelFormat() SWIFT_COMPUTED_PROPERTY { return _pixelFormat; }
    LCMSColorProfile* fn_nullable getColorProfile() SWIFT_COMPUTED_PROPERTY SWIFT_RETURNS_UNRETAINED { return _colorProfile; }
    bool getSRGB() SWIFT_COMPUTED_PROPERTY { return _sRGB; }
    bool getHDR() SWIFT_COMPUTED_PROPERTY { return _hdr; }
    bool getLinear() SWIFT_COMPUTED_PROPERTY { return _colorProfile == nullptr && _sRGB == false; }
    
    const void* fn_nonnull getContents() SWIFT_COMPUTED_PROPERTY { return _contents; }
    long getContentsSize() SWIFT_COMPUTED_PROPERTY { return _width * _height * _depth * _pixelFormat.getSize(); }
    long getWidth() SWIFT_COMPUTED_PROPERTY { return _width; }
    long getHeight() SWIFT_COMPUTED_PROPERTY { return _height; }
    long getDepth() SWIFT_COMPUTED_PROPERTY { return _depth; }
    
    
    ImagePixel getPixel(long x, long y, long z = 0);
    
    /// Checks if the selected channel purely consists of a single colour.
    bool checkIfFlatColor(long channel, float* fn_nullable outColor fn_noescape);
    
    /// Creates a copy of the image container.
    [[nodiscard("Don't forget to release the copied object using the ImageContainerRelease function.")]]
    ImageContainer* fn_nonnull copy() SWIFT_RETURNS_RETAINED;
    
    ImageContainer* fn_nullable extractImageChannel(long channel) SWIFT_RETURNS_RETAINED;
    
    /// Creates a copy of the image container with modifier component type.
    ImageContainer* fn_nonnull createPromoted(PixelComponentType componentType) SWIFT_RETURNS_RETAINED;
    
    ImageContainer* fn_nullable createResampled(ResamplingAlgorithm algorithm, float quality, long width, long height, long depth, bool renormalize = false, ImageToolsError* fn_nullable error fn_noescape = nullptr, void* fn_nullable userInfo fn_noescape = nullptr, ImageToolsProgressCallback fn_nullable progressCallback fn_noescape = nullptr) SWIFT_RETURNS_RETAINED SWIFT_NAME(__createResampledUnsafe(_:quality:width:height:depth:renormalize:error:userInfo:progressCallback:));
    ImageContainer* fn_nullable createDownsampled(ResamplingAlgorithm algorithm, float quality, bool renormalize = false, ImageToolsError* fn_nullable error fn_noescape = nullptr, void* fn_nullable userInfo fn_noescape = nullptr, ImageToolsProgressCallback fn_nullable progressCallback fn_noescape = nullptr) SWIFT_RETURNS_RETAINED SWIFT_NAME(__createDownsampledUnsafe(_:quality:renormalize:error:userInfo:progressCallback:));
    
    ImageContainer* fn_nonnull createSRGBToLinearConverted(bool preserveAlpha) SWIFT_NAME(createSRGBToLinearConverted(preserveAlpha:)) SWIFT_RETURNS_RETAINED;
    ImageContainer* fn_nonnull createLinearToSRGBConverted(bool preserveAlpha) SWIFT_NAME(createLinearToSRGBConverted(preserveAlpha:)) SWIFT_RETURNS_RETAINED;
    ImageContainer* fn_nonnull createSRGBToFloat16LinearConverted(bool preserveAlpha) SWIFT_NAME(createSRGBToFloat16LinearConverted(preserveAlpha:)) SWIFT_RETURNS_RETAINED;
    ImageContainer* fn_nonnull createLinearToUInt8sRGBConverted(bool preserveAlpha) SWIFT_NAME(createLinearToUInt8sRGBConverted(preserveAlpha:)) SWIFT_RETURNS_RETAINED;
    
    /// Estimates number of possible mip levels.
    long calculateMipLevelCount();
    //ImageContainerCollection generateMips(ResamplingAlgorithm algorithm, float quality, bool renormalize, bool ignoreColorSpace);
    
    //void generateCubeMap();
    
    [[nodiscard("Don't forget to release the image using the ASTCImageRelease function.")]]
    ASTCImage* fn_nullable createASTCCompressed(ASTCBlockSize blockSize, float quality, bool containsAlpha = true, bool ldrAlpha = true, bool normalMap = false, void* fn_nullable userInfo fn_noescape = nullptr, ASTCEncoderProgressCallback fn_nullable progressCallback fn_noescape = nullptr) SWIFT_NAME(__createASTCCompressedUnsafe(blockSize:quality:containsAlpha:ldrAlpha:normalMap:userInfo:progressCallback:)) SWIFT_RETURNS_RETAINED;
}
FN_SWIFT_INTERFACE(ImageContainer)
SWIFT_UNCHECKED_SENDABLE
SWIFT_SAFE;


FN_DEFINE_SWIFT_INTERFACE(ImageContainer)
