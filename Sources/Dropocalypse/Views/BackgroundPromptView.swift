import SwiftUI

/// "Make the background transparent?" after adding a picture with a solid background. Shown over
/// the visuals near the top (so the logo stays in view), or in the detached controls window.
struct BackgroundPromptView: View {
    @ObservedObject var model: VisualizerModel

    var body: some View {
        if let prompt = model.backgroundPrompt {
            VStack(alignment: .leading, spacing: 10) {
                Text("Transparent background").font(.headline)
                if !prompt.previewing {
                    Text("This picture has a solid background. Make the background transparent?")
                        .fixedSize(horizontal: false, vertical: true)
                    Text("Works best for logos on a plain color.").font(.caption).foregroundStyle(.secondary)
                    HStack {
                        Button("No, keep it") { model.finishClearBackground(keep: false) }
                            .frame(maxWidth: .infinity)
                        Button("Yes") { model.previewClearBackground(holes: false) }
                            .keyboardShortcut(.defaultAction)
                            .frame(maxWidth: .infinity)
                    }
                } else {
                    Text("Here's how it looks on the visuals.")
                    Toggle("Also clear enclosed areas (like inside letters)",
                           isOn: Binding(get: { prompt.holes }, set: { model.previewClearBackground(holes: $0) }))
                    HStack {
                        Button("Use the original") { model.finishClearBackground(keep: false) }
                            .frame(maxWidth: .infinity)
                        Button("Use it") { model.finishClearBackground(keep: true) }
                            .keyboardShortcut(.defaultAction)
                            .frame(maxWidth: .infinity)
                    }
                }
            }
            .padding(14)
            .frame(maxWidth: 360)
            .background(Palette3D.bar.opacity(0.96), in: RoundedRectangle(cornerRadius: 12))
            .overlay(RoundedRectangle(cornerRadius: 12).strokeBorder(Palette3D.base, lineWidth: 1))
            .environment(\.colorScheme, .dark)
        }
    }
}
