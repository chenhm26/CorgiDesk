#include "transport.hpp"

#include <glib-unix.h>
#include <netinet/tcp.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <cerrno>

namespace fit {

Wake::Wake() : handle(eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {
    if (handle < 0) throw std::runtime_error("Cannot create input event");
}

Wake::~Wake() { close(handle); }

void Wake::signal() const {
    while (eventfd_write(handle, 1) < 0 && errno == EINTR) {}
}

static bool consume(int handle) {
    eventfd_t value;
    while (eventfd_read(handle, &value) < 0) {
        if (errno != EINTR) return false;
    }
    return true;
}

bool Wake::take() const { return consume(handle); }

Transport::~Transport() { g_clear_object(&connection); }

namespace {
struct Attempt {
    GSocketConnection* result{};
    GError* error{};
    bool finished{};
};

void connected(GObject* client, GAsyncResult* result, gpointer data) {
    auto& attempt = *static_cast<Attempt*>(data);
    attempt.result = g_socket_client_connect_finish(G_SOCKET_CLIENT(client), result, &attempt.error);
    attempt.finished = true;
}

gboolean cancelConnect(gint, GIOCondition, gpointer cancel) {
    g_cancellable_cancel(G_CANCELLABLE(cancel));
    return G_SOURCE_REMOVE;
}

gboolean deadline(gpointer cancel) {
    g_cancellable_cancel(G_CANCELLABLE(cancel));
    return G_SOURCE_REMOVE;
}
} // namespace

// Use a private event loop only for cancellable name resolution and TCP connect.
// Desktop traffic never goes through a configured HTTP or SOCKS proxy.
void Transport::open(const Endpoint& endpoint, int cancel) {
    g_autofree char* host = g_ucs4_to_utf8(reinterpret_cast<const gunichar*>(endpoint.host.c_str()),
                                           endpoint.host.size(), nullptr, nullptr, nullptr);
    if (!host) throw Failure::Dns;
    g_autoptr(GMainContext) context = g_main_context_new();
    g_autoptr(GSocketClient) client = g_socket_client_new();
    g_autoptr(GCancellable) interrupt = g_cancellable_new();
    g_autoptr(GSocketConnectable) address = g_network_address_new(host, endpoint.port);
    g_socket_client_set_enable_proxy(client, false);
    g_autoptr(GSource) stop = g_unix_fd_source_new(cancel, G_IO_IN);
    g_source_set_callback(stop, G_SOURCE_FUNC(cancelConnect), interrupt, nullptr);
    g_source_attach(stop, context);
    g_autoptr(GSource) timeout = g_timeout_source_new(20000);
    g_source_set_callback(timeout, deadline, interrupt, nullptr);
    g_source_attach(timeout, context);
    Attempt attempt;
    g_main_context_push_thread_default(context);
    g_socket_client_connect_async(client, address, interrupt, connected, &attempt);
    while (!attempt.finished) g_main_context_iteration(context, true);
    g_main_context_pop_thread_default(context);
    g_source_destroy(stop);
    g_source_destroy(timeout);
    if (!attempt.result) {
        const bool dns = attempt.error && attempt.error->domain == G_RESOLVER_ERROR;
        g_clear_error(&attempt.error);
        if (g_cancellable_is_cancelled(interrupt)) throw Failure::Timeout;
        throw dns ? Failure::Dns : Failure::Connect;
    }
    connection = attempt.result;
    auto socket = g_socket_connection_get_socket(connection);
    g_socket_set_blocking(socket, false);
    fd = g_socket_get_fd(socket);
    int on = 1;
    if (setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on))) throw Failure::Connect;
}

uint64_t Transport::roundTripUs() const {
    tcp_info info{};
    socklen_t size = sizeof(info);
    if (getsockopt(fd, IPPROTO_TCP, TCP_INFO, &info, &size)) return 0;
    return info.tcpi_rtt;
}

bool Transport::receive(apple::Buffer& input) {
    uint8_t block[65536];
    const auto n = recv(fd, block, sizeof(block), MSG_DONTWAIT);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return false;
    if (n <= 0) throw Failure::Closed;
    input.writeBytes(block, n);
    return true;
}

void Transport::sendPending(apple::Buffer& output) {
    blocked = false;
    while (output.size()) {
        auto n = send(fd, output.peek(output.size()), output.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) {
            blocked = true;
            return;
        }
        if (n <= 0) throw Failure::Closed;
        output.skip(n);
    }
}

void Transport::wait(int input, uint32_t timeout) {
    pollfd events[]{{input, POLLIN, 0}, {fd, short(POLLIN | (blocked ? POLLOUT : 0)), 0}};
    if (poll(events, 2, timeout == UINT32_MAX ? -1 : int(timeout)) < 0 && errno != EINTR)
        throw Failure::Closed;
    // Clear an input wake even when there is no socket activity. The next
    // iteration swaps the whole command queue before polling again.
    if (events[0].revents & POLLIN) consume(input);
}

} // namespace fit
