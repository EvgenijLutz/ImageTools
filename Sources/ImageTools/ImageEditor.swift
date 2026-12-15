//
//  ImageEditor.swift
//  ImageTools
//
//  Created by Evgenij Lutz on 02.12.25.
//

import Foundation
import ImageToolsC


@available(macOS 13.3, iOS 16.4, tvOS 16.4, watchOS 9.4, visionOS 1.0, *)
@safe public extension ImageEditor {
    static func create(consuming image: consuming ImageContainer) -> ImageEditor {
        return .__createConsumingUnsafe(image)
    }
    
    
    static func load(path: String, assumedColorProfile: LCMSColorProfile? = nil, assumeSRGB: Bool = true) throws -> sending ImageEditor {
        var error = ImageToolsError()
        let image: ImageEditor? = path.withCString { cString in
            ImageEditor.__loadUnsafe(path: cString, assumedColorProfile, assumeSRGB, &error)
        }
        guard let image else {
            throw error
        }
        
        return image
    }
    
    
    static func load(data: Data, assumedColorProfile: LCMSColorProfile? = nil, assumeSRGB: Bool = true) throws -> sending ImageEditor {
        var error = ImageToolsError()
        let image: ImageEditor? = data.withUnsafeBytes { pointer in
            guard let baseAddress = pointer.baseAddress else { return nil }
            return ImageEditor.__loadUnsafe(buffer: baseAddress, size: data.count, assumedColorProfile, assumeSRGB, &error)
        }
        guard let image else {
            throw error
        }
        
        return image
    }
    
    
    /// Consumes image for editing.
    func edit(consuming image: consuming ImageContainer) {
        __editConsumingUnsafe(image)
    }
    
    
    func flipChannel(_ channelIndex: Int) throws {
        var error = ImageToolsError()
        let success = __flipChannelUnsafe(channelIndex, &error)
        guard success else {
            throw error
        }
    }
    
    
    func setChannel(_ channelIndex: Int, image: ImageContainer, imageChannelIndex: Int) throws {
        var error = ImageToolsError()
        let success = __setChannelUnsafe(channelIndex, image, imageChannelIndex, &error)
        guard success else {
            throw error
        }
    }
    
    
    func setChannel(_ channelIndex: Int, editor: ImageEditor, editorImageChannelIndex: Int) throws {
        var error = ImageToolsError()
        let success = __setChannelUnsafe(channelIndex, editor, editorImageChannelIndex, &error)
        guard success else {
            throw error
        }
    }
    
    
    func setNumComponents(_ numComponents: Int, fill: Float) throws {
        var error = ImageToolsError()
        let success = __setNumComponentsUnsafe(numComponents, fill: fill, error: &error)
        guard success else {
            throw error
        }
    }
    
    
    func resample(_ algorithm: ResamplingAlgorithm, quality: Float,
                  width: Int, height: Int, depth: Int,
                  renormalize: Bool,
                  _ progressCallback: ImageContainerCallback = { _ in }
    ) throws {
        if hdr {
            throw ImageToolsError.other("HDR resampling is unsupported")
        }
        return withImageContainerCallback(progressCallback) { userInfo in
            __resampleUnsafe(algorithm, quality: quality, width: width, height: height, depth: depth, renormalize: renormalize, userInfo: userInfo, progressCallback: imageContainerCCallback)
        }
    }
    
    
    func downsample(_ algorithm: ResamplingAlgorithm, quality: Float,
                    renormalize: Bool,
                    _ progressCallback: ImageContainerCallback = { _ in }
    ) throws {
        if hdr {
            throw ImageToolsError.other("HDR resampling is unsupported")
        }
        return withImageContainerCallback(progressCallback) { userInfo in
            __downsampleUnsafe(algorithm, quality: quality, renormalize: renormalize, userInfo: userInfo, progressCallback: imageContainerCCallback)
        }
    }
    
}
