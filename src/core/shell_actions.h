#pragma once

// The shell plugin actions the compositor runs by name (`<plugin id>/<action
// id>`, docs/intents/shell/plugins.md): the lock triggers, and the shortcuts
// whose work belongs to a plugin. Every such name is written here, once.
namespace shell_actions {

// What every lock trigger runs: the locker plugin draws the lock and unlocks
// through the protocol.
inline constexpr const char *lock = "canvas.lock/lock";

// The settings window opens, or closes when it is open.
inline constexpr const char *settings = "canvas.settings/toggle";

inline constexpr const char *notifications_dismiss = "canvas.notifications/dismiss";
inline constexpr const char *notifications_dismiss_all =
	"canvas.notifications/dismiss-all";

// The media keys (docs/intents/input/keyboard-and-pointer.md).
inline constexpr const char *volume_up = "canvas.audio/volume-up";
inline constexpr const char *volume_down = "canvas.audio/volume-down";
inline constexpr const char *volume_mute = "canvas.audio/volume-mute";
inline constexpr const char *mic_mute = "canvas.audio/mic-mute";
inline constexpr const char *brightness_up = "canvas.brightness/brightness-up";
inline constexpr const char *brightness_down = "canvas.brightness/brightness-down";
inline constexpr const char *media_play_pause = "canvas.audio/media-play-pause";
inline constexpr const char *media_next = "canvas.audio/media-next";
inline constexpr const char *media_previous = "canvas.audio/media-previous";

} // namespace shell_actions
