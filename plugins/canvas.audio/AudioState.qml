pragma Singleton

import Quickshell.Services.Mpris
import Quickshell.Services.Pipewire
import WaylandCanvas.Ui
import QtQuick

// The default speakers and microphone as the bar widget, the panel and the
// volume keys share them, and the music players the media keys talk to. A
// node's volume and mute are filled in only while it is bound, and a player
// is listed only once the service has watched the bus for it, so both live
// here, as long as the shell: a key works from its first press, with no
// widget or panel open (docs/intents/shell/bar.md).
Item {
	id: root

	// One step of the wheel and the volume keys, the share of full volume.
	readonly property real step: 0.05

	readonly property var sink: Pipewire.defaultAudioSink
	readonly property var source: Pipewire.defaultAudioSource
	readonly property var players: Mpris.players.values

	readonly property bool muted: sink != null && sink.audio != null && sink.audio.muted
	readonly property bool micMuted: source != null && source.audio != null
		&& source.audio.muted

	PwObjectTracker {
		objects: {
			var bound = []
			if (root.sink != null) {
				bound.push(root.sink)
			}
			if (root.source != null) {
				bound.push(root.source)
			}
			return bound
		}
	}

	// The speaker glyph for a volume.
	function volumeGlyph(volume, off) {
		if (off || volume <= 0) {
			return "󰖁"
		}
		return volume < 0.34 ? "󰕿" : volume < 0.67 ? "󰖀" : "󰕾"
	}

	function showVolume(api, volume) {
		OnScreenLevel.show(api, {
			glyph: volumeGlyph(volume, muted),
			fraction: volume,
			off: muted,
		})
	}

	// `notches` steps up (positive) or down from the speakers' volume, held
	// between silence and full; the level shows where it landed.
	function stepVolume(api, notches) {
		if (sink == null || sink.audio == null) {
			return
		}
		var volume = Math.max(0, Math.min(1, sink.audio.volume + notches * step))
		sink.audio.volume = volume
		showVolume(api, volume)
	}

	function toggleMute(api) {
		if (sink == null || sink.audio == null) {
			return
		}
		var off = !sink.audio.muted
		sink.audio.muted = off
		OnScreenLevel.show(api, {
			glyph: volumeGlyph(sink.audio.volume, off),
			fraction: sink.audio.volume,
			off: off,
		})
	}

	function toggleMicMute(api) {
		if (source == null || source.audio == null) {
			return
		}
		var off = !source.audio.muted
		source.audio.muted = off
		OnScreenLevel.show(api, {
			glyph: off ? "󰍭" : "󰍬",
			label: off ? "Microphone off" : "Microphone on",
			off: off,
		})
	}

	// The player the media keys talk to: the one playing, else the first
	// that can be controlled; null when none runs.
	function activePlayer() {
		var list = players
		var idle = null
		for (var i = 0; i < list.length; i++) {
			if (list[i].isPlaying) {
				return list[i]
			}
			if (idle == null && list[i].canControl) {
				idle = list[i]
			}
		}
		return idle
	}

	function playPause() {
		var player = activePlayer()
		if (player != null && player.canTogglePlaying) {
			player.togglePlaying()
		}
	}

	function nextTrack() {
		var player = activePlayer()
		if (player != null && player.canGoNext) {
			player.next()
		}
	}

	function previousTrack() {
		var player = activePlayer()
		if (player != null && player.canGoPrevious) {
			player.previous()
		}
	}
}
