import QtQuick
import WaylandCanvas.Ui
import "."

// The Remote desktops panel (docs/intents/apps/remote-desktops.md): the plugin's own button on
// the overview toolbar opens it beside the toolbar's strip. It holds the Remote page: the
// accounts with their sessions, and the form that adds, edits, removes and tests one.
PanelCard {
	id: root

	// The width the page's rows and form are laid out for, and no wider than the room the
	// output leaves beside the toolbar's strip.
	readonly property int pageCard: 644
	readonly property real cardRoom: beside
		? StripLayout.roomBeside(anchorItem.panelSpot.edge, anchorItem.panelSpot.box,
			screenW, UiTheme.edgeMargin)
		: screenW - 2 * UiTheme.edgeMargin
	panelWidth: Math.floor(Math.min(pageCard, cardRoom))

	PanelSectionHeader {
		text: "Remote desktops"
	}

	// The card is clamped to the output's top: what the header leaves is every pixel the
	// page has.
	RemotePage {
		width: parent.width
		api: root.api
		maxHeight: root.screenH - 2 * UiTheme.edgeMargin - 2 * UiTheme.panelPadding
			- UiTheme.sectionHeight - UiTheme.panelSpacing
	}
}
