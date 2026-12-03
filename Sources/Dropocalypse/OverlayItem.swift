import DropocalypseCore
import Foundation

/// One logo or text item. Saved as JSON in the app's support folder (items.json); image items
/// point at a private PNG copy in the same folder.
struct OverlayItem: Codable, Identifiable, Equatable {
    var id = UUID()
    var isText = false
    /// Image file name inside the support folder (images only).
    var file = ""
    /// What the menus show: the original file name, or the text.
    var name = ""
    var text = ""
    /// Index into OverlayLayout.textFontNames / textColors (text only).
    var font = 0
    var color = 0
    /// This item's own Size slider: a multiplier on the Logo panel's Size (OverlayLayout.itemScaleRange).
    var scale: Double = 1

    init(image file: String, name: String) {
        self.file = file
        self.name = name
    }

    init(text: String, font: Int, color: Int) {
        isText = true
        self.text = text
        name = text
        self.font = font
        self.color = color
    }

    private enum CodingKeys: String, CodingKey { case id, isText, file, name, text, font, color, scale }

    /// Items saved before 1.7.0 have no scale: they come back at 1.
    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        id = try c.decodeIfPresent(UUID.self, forKey: .id) ?? UUID()
        isText = try c.decodeIfPresent(Bool.self, forKey: .isText) ?? false
        file = try c.decodeIfPresent(String.self, forKey: .file) ?? ""
        name = try c.decodeIfPresent(String.self, forKey: .name) ?? ""
        text = try c.decodeIfPresent(String.self, forKey: .text) ?? ""
        font = try c.decodeIfPresent(Int.self, forKey: .font) ?? 0
        color = try c.decodeIfPresent(Int.self, forKey: .color) ?? 0
        scale = Double(OverlayLayout.clampItemScale(Float(try c.decodeIfPresent(Double.self, forKey: .scale) ?? 1)))
    }
}
