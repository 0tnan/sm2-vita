// swift atlas.swift Michroma-Regular.ttf > ../src/menu_font.h : the letters of the settings page, two sizes, 4 bits a pixel
import Foundation
import CoreText
import CoreGraphics
let data = CGDataProvider(url: URL(fileURLWithPath: CommandLine.arguments[1]) as CFURL)!
let face = CGFont(data)!
let letters = Array(String((32...126).map { Character(UnicodeScalar($0)!) }) + "ÀÂÇÉÈÊËÎÏÔÙÛàâçéèêëîïôùû×’").map { $0.unicodeScalars.first!.value }
print("#pragma once\n// made by police/atlas.swift from Michroma (SIL Open Font License 1.1, police/OFL.txt)\n#include <cstdint>\nstruct MENU_GLYPH { uint16_t code; int8_t left, top; uint8_t w, h, advance; uint32_t at; };")
for (name, size, slant) in [("Title", 25.0, 0.22), ("Text", 14.0, 0.0), ("Small", 12.0, 0.0)] {
	var m = CGAffineTransform(a: 1, b: 0, c: slant, d: 1, tx: 0, ty: 0)
	let font = CTFontCreateWithGraphicsFont(face, size, &m, nil)
	var bits: [UInt8] = [], table = ""
	for code in letters {
		var ch = UniChar(code), glyph = CGGlyph(0)
		CTFontGetGlyphsForCharacters(font, &ch, &glyph, 1)
		var advance = CGSize.zero
		CTFontGetAdvancesForGlyphs(font, .horizontal, &glyph, &advance, 1)
		var box = CTFontGetBoundingRectsForGlyphs(font, .horizontal, &glyph, nil, 1)
		if box.width == 0 { box = .zero }
		let left = Int(box.minX.rounded(.down)) - 1, bottom = Int(box.minY.rounded(.down)) - 1
		let w = box.width == 0 ? 0 : Int(box.maxX.rounded(.up)) + 1 - left, h = box.width == 0 ? 0 : Int(box.maxY.rounded(.up)) + 1 - bottom
		table += "{\(code),\(left),\(h + bottom),\(w),\(h),\(Int(advance.width.rounded())),\(bits.count)},"
		if w == 0 { continue }
		let c = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w, space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGImageAlphaInfo.none.rawValue)!
		c.setFillColor(gray: 1, alpha: 1)
		var at = CGPoint(x: -left, y: -bottom)
		CTFontDrawGlyphs(font, &glyph, &at, 1, c)
		let p = c.data!.assumingMemoryBound(to: UInt8.self)
		for y in 0..<h { for x in stride(from: 0, to: w, by: 2) { bits.append((p[y * w + x] >> 4) << 4 | (x + 1 < w ? p[y * w + x + 1] >> 4 : 0)) } }
	}
	print("static const MENU_GLYPH menu\(name)[] = {\(table)};\nstatic const uint8_t menu\(name)Bits[] = {" + bits.map(String.init).joined(separator: ",") + "};")
}
