#include "remote/ending_probe.h"

#include <memory>
#include <string_view>
#include <utility>

#include "core/json.h"

namespace remote {

namespace {

// The compositor answers from its own loop at once; a socket that has said nothing by now is not
// going to.
constexpr unsigned socket_timeout_s = 2;
constexpr std::string_view request = "{\"id\":1,\"method\":\"state\"}\n";

using ErrorPtr = Handle<GError, g_error_free>;

// One ask under way: it lives as long as a callback of it is pending.
struct Ask {
	EndingProbe::Answer answer;
	Lifetime::Token token;
	Handle<GCancellable, g_object_unref> cancel;
	Handle<GSocketConnection, g_object_unref> connection;
	Handle<GDataInputStream, g_object_unref> lines;
};

void settle(const std::shared_ptr<Ask> &ask, bool ending) {
	if (!ask->token.expired()) {
		ask->answer(ending);
	}
}

// The `ending` of the state's answer line.
bool says_ending(const char *line) {
	const JsonParserPtr parser = parse_json(line);
	JsonObject *answer = root_object(parser);
	JsonObject *state = answer != nullptr ? node_object(json_object_get_member(answer, "result")) : nullptr;
	JsonNode *ending = state != nullptr ? json_object_get_member(state, "ending") : nullptr;
	return ending != nullptr && json_node_get_node_type(ending) == JSON_NODE_VALUE
		&& json_node_get_value_type(ending) == G_TYPE_BOOLEAN && json_node_get_boolean(ending);
}

void read_answer(const std::shared_ptr<Ask> &ask) {
	const AsyncCallback read = completion([ask](GObject *source, GAsyncResult *result) {
		GError *raw = nullptr;
		const Handle<char, g_free> line(
			g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(source), result, nullptr, &raw));
		const ErrorPtr error(raw);
		settle(ask, line != nullptr && says_ending(line.get()));
	});
	g_data_input_stream_read_line_async(ask->lines.get(), G_PRIORITY_DEFAULT, ask->cancel.get(),
		read.function, read.data);
}

void send_request(const std::shared_ptr<Ask> &ask) {
	const AsyncCallback wrote = completion([ask](GObject *source, GAsyncResult *result) {
		GError *raw = nullptr;
		const gboolean written = g_output_stream_write_all_finish(G_OUTPUT_STREAM(source), result, nullptr, &raw);
		const ErrorPtr error(raw);
		if (!written) {
			settle(ask, false);
			return;
		}
		read_answer(ask);
	});
	g_output_stream_write_all_async(g_io_stream_get_output_stream(G_IO_STREAM(ask->connection.get())),
		request.data(), request.size(), G_PRIORITY_DEFAULT, ask->cancel.get(), wrote.function, wrote.data);
}

struct Later {
	Lifetime::Token token;
	EndingProbe::Answer answer;
};

} // namespace

EndingProbe::EndingProbe(std::string socket_path)
	: socket_path_(std::move(socket_path)), cancel_(g_cancellable_new()) {}

EndingProbe::~EndingProbe() {
	g_cancellable_cancel(cancel_.get());
}

void EndingProbe::ask(Answer answer) {
	if (socket_path_.empty()) {
		g_idle_add_once([](gpointer data) {
			const std::unique_ptr<Later> job(static_cast<Later *>(data));
			if (!job->token.expired()) {
				job->answer(false);
			}
		}, new Later{life_.token(), std::move(answer)});
		return;
	}
	auto exchange = std::make_shared<Ask>();
	exchange->answer = std::move(answer);
	exchange->token = life_.token();
	exchange->cancel.reset(static_cast<GCancellable *>(g_object_ref(cancel_.get())));
	const AsyncCallback connected = completion([exchange](GObject *source, GAsyncResult *result) {
		GError *raw = nullptr;
		exchange->connection.reset(g_socket_client_connect_finish(G_SOCKET_CLIENT(source), result, &raw));
		const ErrorPtr error(raw);
		if (exchange->connection == nullptr) {
			settle(exchange, false);
			return;
		}
		exchange->lines.reset(g_data_input_stream_new(
			g_io_stream_get_input_stream(G_IO_STREAM(exchange->connection.get()))));
		g_data_input_stream_set_newline_type(exchange->lines.get(), G_DATA_STREAM_NEWLINE_TYPE_LF);
		send_request(exchange);
	});
	const Handle<GSocketClient, g_object_unref> client(g_socket_client_new());
	g_socket_client_set_timeout(client.get(), socket_timeout_s);
	const Handle<GSocketAddress, g_object_unref> address(g_unix_socket_address_new(socket_path_.c_str()));
	g_socket_client_connect_async(client.get(), G_SOCKET_CONNECTABLE(address.get()), cancel_.get(),
		connected.function, connected.data);
}

} // namespace remote
