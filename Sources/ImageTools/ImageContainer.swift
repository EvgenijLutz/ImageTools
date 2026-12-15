//
//  ImageContainer.swift
//  ImageTools
//
//  Created by Evgenij Lutz on 11.11.25.
//

import Foundation
import ImageToolsC
import ASTCEncoder


public typealias ImageContainerCallback = (_ progress: Float) -> Void

fileprivate struct CallbackContext {
    var progressCallback: ImageContainerCallback
}

@available(macOS 13.3, iOS 16.4, tvOS 16.4, watchOS 9.4, visionOS 1.0, *)
// Error: duplicated symbol
//@_cdecl("ImageContainerCCallback")
func imageContainerCCallback(_ userInfo: UnsafeMutableRawPointer?, _ progress: Float) -> Bool {
    userInfo?.withMemoryRebound(to: CallbackContext.self, capacity: 1) { pointer in
        pointer.pointee.progressCallback(progress)
    }
    
    return Task.isCancelled
}

@available(macOS 13.3, iOS 16.4, tvOS 16.4, watchOS 9.4, visionOS 1.0, *)
func withImageContainerCallback<T>(_ callback: ImageContainerCallback, action: (_ userInfo: UnsafeMutableRawPointer?) throws -> T) rethrows -> T {
    return try withoutActuallyEscaping(callback) { escapingClosure in
        var callbackContext = CallbackContext(progressCallback: escapingClosure)
        return try withUnsafeMutablePointer(to: &callbackContext) { pointer in
            try action(pointer)
        }
    }
}



@available(macOS 13.3, iOS 16.4, tvOS 16.4, watchOS 9.4, visionOS 1.0, *)
public extension ImageContainer {
    /// Encodes the image as PNG data.
    /// - Parameter compressionLevel: Clamped to [0, 1] without throwing, from no compression to maximum compression. Defaults to 0.5, also used for NaN. PNG is lossless at every level.
    /// - Throws: An `ImageToolsError` if export fails, including for unsupported HDR images.
    func exportPNG(compressionLevel: Float = 0.5) throws -> Data {
        var contents: UnsafeMutableRawPointer?
        var size = 0
        var error = ImageToolsError()
        guard __exportPNGUnsafe(&contents, &size, compressionLevel: compressionLevel, error: &error), let contents else {
            throw error
        }

        // Transfer ownership of the malloc allocation to Data.
        return Data(bytesNoCopy: contents, count: size, deallocator: .free)
    }


    /// Writes the image as PNG to a local file URL.
    /// - Parameter compressionLevel: Clamped to [0, 1] without throwing, from no compression to maximum compression. Defaults to 0.5, also used for NaN. PNG is lossless at every level.
    /// - Throws: An `ImageToolsError` if export fails, including for unsupported HDR images.
    func exportPNG(to url: URL, compressionLevel: Float = 0.5) throws {
        guard url.isFileURL else {
            throw ImageToolsError.other("PNG export requires a file URL")
        }
        try exportPNG(to: url.path(percentEncoded: false), compressionLevel: compressionLevel)
    }


    /// Writes the image as PNG to a filesystem path.
    /// - Parameter compressionLevel: Clamped to [0, 1] without throwing, from no compression to maximum compression. Defaults to 0.5, also used for NaN. PNG is lossless at every level.
    /// - Throws: An `ImageToolsError` if export fails, including for unsupported HDR images.
    func exportPNG(to path: String, compressionLevel: Float = 0.5) throws {
        guard path.isEmpty == false, path.utf8.contains(0) == false else {
            throw ImageToolsError.other("Invalid PNG file path")
        }
        var error = ImageToolsError()
        let success = path.withCString { cString in
            __exportPNGUnsafe(path: cString, compressionLevel: compressionLevel, error: &error)
        }
        if success == false {
            throw error
        }
    }


    /// Encodes the image as AVIF data.
    /// - Parameter quality: Clamped to [0, 1] without throwing, from lowest to highest quality. Defaults to 0.9, also used for NaN.
    /// - Parameter transfer: Use automatic for SDR or specify PQ or HLG for already encoded HDR samples.
    /// - Throws: An `ImageToolsError` if export fails.
    func exportAVIF(quality: Float = 0.9, transfer: AVIFTransfer = .automatic) throws -> Data {
        var contents: UnsafeMutableRawPointer?
        var size = 0
        var error = ImageToolsError()
        guard __exportAVIFUnsafe(&contents, &size, quality: quality, transfer: transfer, error: &error), let contents else {
            throw error
        }

        // Transfer ownership of the malloc allocation to Data.
        return Data(bytesNoCopy: contents, count: size, deallocator: .free)
    }


    /// Writes the image as AVIF to a local file URL.
    /// - Parameter quality: Clamped to [0, 1] without throwing, from lowest to highest quality. Defaults to 0.9, also used for NaN.
    /// - Parameter transfer: Use automatic for SDR or specify PQ or HLG for already encoded HDR samples.
    /// - Throws: An `ImageToolsError` if export fails.
    func exportAVIF(to url: URL, quality: Float = 0.9, transfer: AVIFTransfer = .automatic) throws {
        guard url.isFileURL else {
            throw ImageToolsError.other("AVIF export requires a file URL")
        }
        try exportAVIF(to: url.path(percentEncoded: false), quality: quality, transfer: transfer)
    }


    /// Writes the image as AVIF to a filesystem path.
    /// - Parameter quality: Clamped to [0, 1] without throwing, from lowest to highest quality. Defaults to 0.9, also used for NaN.
    /// - Parameter transfer: Use automatic for SDR or specify PQ or HLG for already encoded HDR samples.
    /// - Throws: An `ImageToolsError` if export fails.
    func exportAVIF(to path: String, quality: Float = 0.9, transfer: AVIFTransfer = .automatic) throws {
        guard path.isEmpty == false, path.utf8.contains(0) == false else {
            throw ImageToolsError.other("Invalid AVIF file path")
        }
        var error = ImageToolsError()
        let success = path.withCString { cString in
            __exportAVIFUnsafe(path: cString, quality: quality, transfer: transfer, error: &error)
        }
        if success == false {
            throw error
        }
    }


    /// Loads an image from a path.
    ///
    /// - Parameter path: Path to load image from.
    /// - Parameter assumeSRGB: Assume the color profile to be sRGB if it could not be determined during the image loading process.
    static func load(path: String, assumedColorProfile: LCMSColorProfile? = nil, assumeSRGB: Bool = true) throws -> sending ImageContainer {
        var error = ImageToolsError()
        let image: ImageContainer? = path.withCString { cString in
            ImageContainer.__loadUnsafe(path: cString, assumedColorProfile, assumeSRGB, &error)
        }
        guard let image else {
            throw error
        }
        
        return image
    }
    
    
    /// Loads an image from a path.
    ///
    /// - Parameter path: Path to load image from.
    /// - Parameter assumeSRGB: Assume the color profile to be sRGB if it could not be determined during the image loading process.
    static func load(data: Data, assumedColorProfile: LCMSColorProfile? = nil, assumeSRGB: Bool = true) throws -> sending ImageContainer {
        var error = ImageToolsError()
        let image: ImageContainer? = data.withUnsafeBytes { pointer in
            guard let baseAddress = pointer.baseAddress else { return nil }
            return ImageContainer.__loadUnsafe(buffer: baseAddress, size: data.count, assumedColorProfile, assumeSRGB, &error)
        }
        guard let image else {
            throw error
        }
        
        return image
    }
    
    
    static func load(path: String, assumedColorProfile: LCMSColorProfile? = nil, assumeSRGB: Bool = true) async throws -> sending ImageContainer {
        try await Task { @concurrent in
            return try ImageContainer.load(path: path, assumedColorProfile: assumedColorProfile, assumeSRGB: assumeSRGB)
        }.value
    }
    
    
    static func load(data: Data, assumedColorProfile: LCMSColorProfile? = nil, assumeSRGB: Bool = true) async throws -> sending ImageContainer {
        try await Task { @concurrent in
            return try ImageContainer.load(data: data, assumedColorProfile: assumedColorProfile, assumeSRGB: assumeSRGB)
        }.value
    }
}


@available(macOS 13.3, iOS 16.4, tvOS 16.4, watchOS 9.4, visionOS 1.0, *)
public extension ImageContainer {
    //func createResampled() {
    //
    //}
    
    func createResampled(_ algorithm: ResamplingAlgorithm, quality: Float,
                         width: Int, height: Int, depth: Int,
                         renormalize: Bool,
                         _ progressCallback: ImageContainerCallback = { _ in }
    ) throws -> ImageContainer {
        return try withImageContainerCallback(progressCallback) { userInfo in
            var error = ImageToolsError()
            let image = __createResampledUnsafe(algorithm, quality: quality, width: width, height: height, depth: depth, renormalize: renormalize, error: &error, userInfo: userInfo, progressCallback: imageContainerCCallback)
            guard let image else {
                throw error.unwrapError()
            }
            return image
        }
    }
    
    
    func createDownsampled(_ algorithm: ResamplingAlgorithm, quality: Float,
                           renormalize: Bool,
                           _ progressCallback: ImageContainerCallback = { _ in }
    ) throws -> ImageContainer {
        return try withImageContainerCallback(progressCallback) { userInfo in
            var error = ImageToolsError()
            let image = __createDownsampledUnsafe(algorithm, quality: quality, renormalize: renormalize, error: &error, userInfo: userInfo, progressCallback: imageContainerCCallback)
            guard let image else {
                throw error.unwrapError()
            }
            return image
        }
    }
    
    
    func createASTCCompressed(blockSize: ASTCBlockSize,
                              quality: ASTCCompressionQuality,
                              containsAlpha: Bool,
                              ldrAlpha: Bool,
                              normalMap: Bool,
                              _ progressCallback: ASTCEncoderCallback = { _, _ in }
    ) throws -> ASTCImage {
        return try withASTCEncoderCallback(progressCallback) { userInfo in
            let image = __createASTCCompressedUnsafe(blockSize: blockSize,
                                                     quality: quality,
                                                     containsAlpha: containsAlpha,
                                                     ldrAlpha: ldrAlpha,
                                                     normalMap: normalMap,
                                                     userInfo: userInfo) { userInfo, progress, info in
                astcEncoderCCallback(userInfo, progress, info)
            }
            
            guard let image else {
                throw ImageToolsError.other("Could not compress to ASTC image")
            }
            
            return image
        }
    }
    
}
