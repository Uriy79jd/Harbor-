import SwiftUI

/// The frame every Harbor app stands in: its name at the top, its content, and its buttons above the navigation bar.
struct AppPage<Content: View, Bar: View>: View {
    @EnvironmentObject private var chrome: Chrome
    let title: String
    var back: (() -> Void)?
    @ViewBuilder let content: Content
    @ViewBuilder let bar: Bar

    init(_ title: String, back: (() -> Void)? = nil, @ViewBuilder content: () -> Content, @ViewBuilder bar: () -> Bar) {
        self.title = title
        self.back = back
        self.content = content()
        self.bar = bar()
    }

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 6) {
                if let back {
                    Button(action: back) {
                        GlyphShape(glyph: .back)
                            .stroke(Color.ink, style: StrokeStyle(lineWidth: 2.2, lineCap: .round, lineJoin: .round))
                            .frame(width: 24, height: 24)
                            .frame(width: 44, height: 44)
                            .contentShape(Rectangle())
                    }
                    .buttonStyle(Pressed())
                    .accessibilityLabel("Back")
                    .padding(.leading, -12)
                }
                Text(title)
                    .font(back == nil ? .wide(30, .medium) : .wide(22, .medium))
                    .lineLimit(1)
                    .minimumScaleFactor(0.7)
                    .accessibilityAddTraits(.isHeader)
                Spacer(minLength: 0)
            }
            .frame(minHeight: 48)
            .padding(.horizontal, 24)
            .padding(.top, chrome.top + 6)
            .padding(.bottom, 8)
            if Bar.self == EmptyView.self {
                // It scrolls on under the navigation buttons and fades out before it reaches them.
                content
                    .safeAreaInset(edge: .bottom, spacing: 0) { Color.clear.frame(height: chrome.bottom) }
                    .overlay(alignment: .bottom) {
                        LinearGradient(stops: [.init(color: .page.opacity(0), location: 0), .init(color: .page.opacity(0.94), location: 0.42), .init(color: .page, location: 1)],
                                       startPoint: .top, endPoint: .bottom)
                            .frame(height: chrome.bottom + 22)
                            .allowsHitTesting(false)
                    }
            } else {
                content
            }
            if Bar.self != EmptyView.self {
                VStack(spacing: 10) { bar }
                    .padding(.horizontal, 20)
                    .padding(.top, 10)
                    .padding(.bottom, chrome.bottom + 8)
            }
        }
        .foregroundStyle(Color.ink)
        .background(Color.page)
        .ignoresSafeArea(.container)
    }
}

extension AppPage where Bar == EmptyView {
    init(_ title: String, back: (() -> Void)? = nil, @ViewBuilder content: () -> Content) {
        self.init(title, back: back, content: content, bar: { EmptyView() })
    }
}

/// What scrolls inside a page.
struct PageScroll<Content: View>: View {
    @EnvironmentObject private var chrome: Chrome
    @ViewBuilder let content: Content

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 18) { content }
                .frame(maxWidth: 620, alignment: .leading)
                .frame(maxWidth: .infinity)
                .padding(.horizontal, 20)
                .padding(.top, 6)
                .padding(.bottom, 24)
        }
    }
}

/// A group of rows.
struct Card<Content: View>: View {
    @ViewBuilder let content: Content

    var body: some View {
        VStack(alignment: .leading, spacing: 0) { content }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.horizontal, 18)
            .padding(.vertical, 4)
            .background(Color.card, in: RoundedRectangle(cornerRadius: 24, style: .continuous))
    }
}

struct FactRow: View {
    let name: String, value: String
    init(_ name: String, _ value: String) { self.name = name; self.value = value }

    var body: some View {
        HStack(alignment: .firstTextBaseline) {
            Text(name)
            Spacer(minLength: 16)
            Text(value).foregroundStyle(Color.quiet).monospacedDigit().multilineTextAlignment(.trailing).textSelection(.enabled)
        }
        .padding(.vertical, 12)
        .overlay(alignment: .top) { Divider().overlay(Color.hairline) }
        .accessibilityElement(children: .combine)
    }
}

struct WideButton: View {
    let title: String, strong: Bool, action: () -> Void
    @Environment(\.isEnabled) private var isEnabled

    init(_ title: String, strong: Bool, action: @escaping () -> Void) {
        self.title = title
        self.strong = strong
        self.action = action
    }

    var body: some View {
        Button(action: action) {
            Text(title)
                .font(.headline)
                .foregroundStyle(strong ? Color.onAccent : Color.accentInk)
                .frame(maxWidth: .infinity, minHeight: 50)
                .background(strong ? Color.accentInk : Color.card, in: Capsule())
                .opacity(isEnabled ? 1 : 0.5)
        }
        .buttonStyle(Pressed())
    }
}

/// Gives a little under the finger.
struct Pressed: ButtonStyle {
    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .scaleEffect(configuration.isPressed ? 0.96 : 1)
            .opacity(configuration.isPressed ? 0.75 : 1)
            .animation(configuration.isPressed ? .easeOut(duration: 0.1) : .spring(response: 0.36, dampingFraction: 0.55), value: configuration.isPressed)
    }
}
