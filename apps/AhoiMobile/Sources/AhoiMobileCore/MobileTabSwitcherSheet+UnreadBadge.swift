import SwiftUI

/// The unread count of a tab whose page announces one in its title.
struct MobileUnreadTabBadge: View {
    let unread: MobileUnreadTitle
    let tint: Color

    var body: some View {
        Text(unread.badgeText)
            .font(.caption2.weight(.semibold))
            .monospacedDigit()
            .foregroundStyle(.white)
            .padding(.horizontal, 6)
            .frame(minWidth: 20, minHeight: 20)
            .background(tint, in: Capsule())
            .accessibilityLabel(CompanionL10n.format(
                "browser.tab.unread_count",
                fallback: "%d unread",
                unread.count
            ))
    }
}
