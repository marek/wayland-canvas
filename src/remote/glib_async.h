#pragma once

#include <gio/gio.h>

#include <functional>
#include <memory>
#include <utility>

// What the session's classes share of glib's callbacks, all on the default main context.
namespace remote {

// A GAsyncReadyCallback and its data: `function(source, result)` runs once, then it is freed.
struct AsyncCallback {
	GAsyncReadyCallback function;
	gpointer data;
};

template <typename F>
AsyncCallback completion(F function) {
	struct Holder {
		F function;
		static void run(GObject *source, GAsyncResult *result, gpointer data) {
			const std::unique_ptr<Holder> self(static_cast<Holder *>(data));
			self->function(source, result);
		}
	};
	return {&Holder::run, new Holder{std::move(function)}};
}

// Dies with its owner: a completion that outlives the object that started it asks its token
// before it touches the object.
class Lifetime {
public:
	using Token = std::weak_ptr<void>;

	Token token() const { return alive_; }

private:
	std::shared_ptr<void> alive_ = std::make_shared<char>();
};

// A timer of the default context: it runs one function after a delay, or on each period until
// the function says stop. Destroying it, or arming it again, drops what was pending. The
// function may arm or cancel the timer; it must not destroy it.
class Timer {
public:
	Timer() = default;
	~Timer() { cancel(); }
	Timer(const Timer &) = delete;
	Timer &operator=(const Timer &) = delete;

	void after(unsigned ms, std::function<void()> function) {
		every(ms, [function = std::move(function)] {
			function();
			return false;
		});
	}

	// `function` returns whether to go on.
	void every(unsigned ms, std::function<bool()> function) {
		cancel();
		function_ = std::move(function);
		id_ = g_timeout_add(ms, [](gpointer data) -> gboolean {
			Timer *self = static_cast<Timer *>(data);
			const guint armed = self->id_;
			const std::function<bool()> function = self->function_;
			const bool again = function();
			if (self->id_ != armed) {
				return G_SOURCE_REMOVE;
			}
			if (!again) {
				self->id_ = 0;
				self->function_ = nullptr;
			}
			return again ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
		}, this);
	}

	void cancel() {
		if (id_ != 0) {
			g_source_remove(id_);
			id_ = 0;
		}
		function_ = nullptr;
	}

	bool armed() const { return id_ != 0; }

private:
	guint id_ = 0;
	std::function<bool()> function_;
};

} // namespace remote
