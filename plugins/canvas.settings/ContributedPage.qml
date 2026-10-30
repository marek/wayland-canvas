import QtQuick

// A settings page a plugin contributed (docs/intents/shell/plugins.md), made as
// every contribution is: with the api of the plugin it belongs to and the most
// height the card leaves a list, both in hand from its first binding. The page
// is as wide as the card and reports its height as implicitHeight.
Item {
	id: root

	required property var page // {name, component, api}
	required property real maxHeight

	// The page's own item, made again when the tab shows another page.
	property Item made: null
	property string madeName: ""

	width: parent.width
	implicitHeight: made !== null ? made.implicitHeight : 0

	function make() {
		if (page == null || page.name === madeName) {
			return
		}
		if (made !== null) {
			made.destroy()
		}
		madeName = page.name
		made = page.component.createObject(root, {api: page.api, maxHeight: maxHeight})
		if (made === null) {
			console.warn("[plugins] settings page " + page.name + " did not instantiate")
			return
		}
		made.width = Qt.binding(function() { return root.width })
		made.maxHeight = Qt.binding(function() { return root.maxHeight })
	}

	onPageChanged: make()
	Component.onCompleted: make()
}
