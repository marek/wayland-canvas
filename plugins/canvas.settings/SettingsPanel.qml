import QtQuick
import WaylandCanvas.Ui
import "."

// The settings panel: canvas.conf's shortcuts, commands, gestures, session and
// input through the compositor's socket, the shell's own bar and toolbar
// through api.shell, and the pages plugins contribute (api.shell.settingsPages),
// as one card of tabs. SettingsModel owns the socket and the one write; each
// tab reads it.
PanelCard {
	id: root

	// Each tab's share of the row, at most 78 px: that holds the longest
	// built-in name ("Shortcuts") without eliding. The card is as wide as its
	// shown tabs need so every label stays on the one row, and no wider than
	// the room the output leaves it (beside the toolbar's strip, or hanging
	// from the top centre): past that the tabs' shares narrow together
	// (PanelTabs divides the card equally) and a label longer than its share
	// elides.
	readonly property int tabShare: 78
	readonly property real cardRoom: beside
		? StripLayout.roomBeside(anchorItem.panelSpot.edge, anchorItem.panelSpot.box,
			screenW, UiTheme.edgeMargin)
		: screenW - 2 * UiTheme.edgeMargin
	panelWidth: Math.floor(Math.min(shownTabs.length * tabShare + 2 * UiTheme.panelPadding,
		cardRoom))

	SettingsModel {
		id: settingsModel
		api: root.api
		open: root.open
	}

	// Two fixed-height lines: the paths of the two files the panel edits.
	readonly property int footerHeight: 2 * UiTheme.detailHeight + 2

	// The most a scrollable list may take: the card is clamped to the output's
	// top, so what the tabs, separator and footer leave is every pixel the
	// list has.
	readonly property real listMaxHeight: screenH - 2 * UiTheme.edgeMargin
		- 2 * UiTheme.panelPadding - UiTheme.rowHeight - 3 * UiTheme.panelSpacing
		- footerHeight - 1

	// The tabs, in the order the row shows them: the built-in ones, a tab for
	// each page a plugin contributes, then Plugins, which is there while any
	// plugin declares settings (docs/intents/shell/plugins.md).
	readonly property var tabs: [
		{id: "shortcuts", label: "Shortcuts", component: shortcutsTab},
		{id: "gestures", label: "Gestures", component: gesturesTab},
		{id: "session", label: "Session", component: sessionTab},
		{id: "toolbar", label: "Toolbar", component: toolbarTab},
		{id: "bar", label: "Bar", component: barTab},
		{id: "input", label: "Input", component: inputTab},
	].concat(pageTabs, [
		{id: "plugins", label: "Plugins", component: pluginsTab,
			shown: api.shell.pluginSettingsPages.length > 0},
	])
	readonly property var pageTabs: api.shell.settingsPages.map(function(page) {
		return {id: page.name, label: page.label, component: contributedTab, page: page}
	})
	readonly property var shownTabs: tabs.filter(function(each) {
		return each.shown !== false
	})

	property string tab: "shortcuts"
	readonly property var currentTab: shownTabs.find(function(each) {
		return each.id === tab
	}) || shownTabs[0]

	PanelTabs {
		tabs: root.shownTabs
		current: root.currentTab.id
		onChosen: function(id) { root.tab = id }
	}

	Loader {
		width: parent.width
		sourceComponent: root.currentTab.component
	}

	Component {
		id: shortcutsTab

		ShortcutsTab {
			model: settingsModel
			maxHeight: root.listMaxHeight
		}
	}

	Component {
		id: gesturesTab

		GesturesTab {
			model: settingsModel
		}
	}

	Component {
		id: sessionTab

		SessionTab {
			model: settingsModel
			maxHeight: root.listMaxHeight
		}
	}

	Component {
		id: toolbarTab

		ToolbarTab {
			shell: root.api.shell
		}
	}

	Component {
		id: barTab

		BarTab {
			shell: root.api.shell
		}
	}

	Component {
		id: inputTab

		InputTab {
			model: settingsModel
			maxHeight: root.listMaxHeight
		}
	}

	Component {
		id: pluginsTab

		PluginsTab {
			shell: root.api.shell
			maxHeight: root.listMaxHeight
		}
	}

	Component {
		id: contributedTab

		ContributedPage {
			page: root.currentTab.page
			maxHeight: root.listMaxHeight
		}
	}

	PanelSeparator {}

	Column {
		width: parent.width
		spacing: 2

		PanelText {
			height: UiTheme.detailHeight
			verticalAlignment: Text.AlignVCenter
			width: parent.width
			elide: Text.ElideRight
			dim: true
			font.pixelSize: UiTheme.fontSmall
			text: settingsModel.settings && settingsModel.settings.path
				? settingsModel.settings.path : ""
		}

		PanelText {
			height: UiTheme.detailHeight
			verticalAlignment: Text.AlignVCenter
			width: parent.width
			elide: Text.ElideRight
			dim: true
			font.pixelSize: UiTheme.fontSmall
			text: api.shell.configPath
		}
	}
}
