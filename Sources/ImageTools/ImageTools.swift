//
//  ImageTools.swift
//  ImageTools
//
//  Created by Evgenij Lutz on 04.09.25.
//

import Foundation
import LittleCMS
@_exported import ImageToolsC


@available(macOS 13.3, iOS 16.4, tvOS 16.4, watchOS 9.4, visionOS 1.0, *)
public extension PixelComponentType {
    /// Returns size in bytes
    var size: Int {
        getPixelComponentTypeSize(self)
    }
}


#if canImport(CoreGraphics)

import CoreGraphics


@available(macOS 13.3, iOS 16.4, tvOS 16.4, watchOS 9.4, visionOS 1.0, *)
public extension ImageContainer {
    var cgImage: CGImage  {
        get throws {
            let contents = Data(bytes: contents, count: contentsSize)
            guard let dataProvider = CGDataProvider(data: contents as CFData) else {
                throw ImageToolsError.other("Something is wrong with image data")
            }
            
            let numComponents = Int(pixelFormat.numComponents)
            let componentType = pixelFormat.componentType
            
            let cgColorProfile: CGColorSpace = try {
                // Match the stored signal directly. An extended linear color space would reinterpret PQ or HLG code values.
                if hdr {
                    let name: CFString
                    switch (colorDescription.transferFunction, colorDescription.primaries) {
                    case (.linear, _) where numComponents <= 2:
                        name = CGColorSpace.extendedLinearGray
                    case (_, _) where numComponents <= 2:
                        throw ImageToolsError.other("Core Graphics requires RGB for PQ and HLG images")
                    case (.linear, .bt709):
                        name = CGColorSpace.extendedLinearSRGB
                    case (.linear, .displayP3):
                        name = CGColorSpace.extendedLinearDisplayP3
                    case (.linear, .bt2020):
                        name = CGColorSpace.extendedLinearITUR_2020
                    case (.pq, .bt2020):
                        name = CGColorSpace.itur_2100_PQ
                    case (.hlg, .bt2020):
                        name = CGColorSpace.itur_2100_HLG
                    case (.pq, .displayP3):
                        name = CGColorSpace.displayP3_PQ
                    case (.hlg, .displayP3):
                        name = CGColorSpace.displayP3_HLG
                    case (.pq, .bt709):
                        name = CGColorSpace.itur_709_PQ
                    case (.hlg, .bt709):
                        name = CGColorSpace.itur_709_HLG
                    default:
                        //throw ImageToolsError.other("Unsupported or unspecified HDR color space")
                        name = CGColorSpace.extendedLinearDisplayP3
                    }
                    guard let space = CGColorSpace(name: name) else {
                        throw ImageToolsError.other("HDR color space unavailable")
                    }
                    return space
                }

                // Check if there is iCC profile
                if let colorProfile = colorProfile?.cgColorSpace {
                    return colorProfile
                }
                
                let colorSpaceName: CFString
                if numComponents <= 2 {
                    colorSpaceName = srgb ? CGColorSpace.genericGrayGamma2_2 : CGColorSpace.linearGray
                }
                else {
                    switch (colorDescription.transferFunction, colorDescription.primaries) {
                    case (.sRGB, .displayP3):
                        colorSpaceName = CGColorSpace.displayP3
                    case (.linear, .displayP3):
                        colorSpaceName = CGColorSpace.linearDisplayP3
                    case (.linear, .bt2020):
                        colorSpaceName = CGColorSpace.linearITUR_2020
                    case (.bt709, .bt709):
                        colorSpaceName = CGColorSpace.itur_709
                    case (.sRGB, .bt709), (.sRGB, .unspecified):
                        colorSpaceName = CGColorSpace.sRGB
                    case (.linear, _):
                        colorSpaceName = CGColorSpace.genericRGBLinear
                    default:
                        throw ImageToolsError.other("Unsupported or unspecified color space")
                    }
                }
                
                guard let colorProfile = CGColorSpace(name: colorSpaceName) else {
                    throw ImageToolsError.other("No color space :(")
                }
                
                return colorProfile
            }()
            
            let alphaMask: UInt32
            switch numComponents {
            case 1: alphaMask = CGImageAlphaInfo.none.rawValue
            case 2: alphaMask = CGImageAlphaInfo.last.rawValue
            case 3: alphaMask = CGImageAlphaInfo.none.rawValue
            case 4: alphaMask = CGImageAlphaInfo.last.rawValue
            default: throw ImageToolsError.other("Unsupported number of pixel components: \(numComponents)")
            }
            
            let componentMask: UInt32
            let orderMask: UInt32
            switch componentType {
            case .uint8:
                componentMask = CGImageComponentInfo.integer.rawValue
                orderMask = CGImageByteOrderInfo.orderDefault.rawValue
                
            case .float16:
                componentMask = CGImageComponentInfo.float.rawValue
                orderMask = CGImageByteOrderInfo.order16Little.rawValue
                
            case .float32:
                componentMask = CGImageComponentInfo.float.rawValue
                orderMask = CGImageByteOrderInfo.order32Little.rawValue
                
            @unknown default:
                throw ImageToolsError.other("Unknown pixel component type")
            }
            
            let componentSize = Int(pixelFormat.size) / numComponents
            
            let image = CGImage(
                width: width,
                height: height,
                bitsPerComponent: componentSize * 8,
                bitsPerPixel: componentSize * 8 * numComponents,
                bytesPerRow: width * componentSize * numComponents,
                space: cgColorProfile,
                bitmapInfo: .init(rawValue: componentMask | orderMask | alphaMask),
                provider: dataProvider,
                decode: nil,
                shouldInterpolate: true,
                intent: .defaultIntent
            )
            guard let image else {
                throw ImageToolsError.other("Could not create CGImage")
            }
            
            return image
        }
    }
}

#endif
