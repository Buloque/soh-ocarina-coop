// Regression test for "host again / switch room": ZNetworking::Enable() ignores a request while the old
// connection is open, so the client has to Disable() first (ZeldaOnlineClient::Connect does).
#include "ZNetworking.hpp"

#include <cstdint>
#include <cstdio>

namespace {

struct Client : ZeldaOnline::ZNetworking {
    int connects = 0;
    int disconnects = 0;
    void OnConnected() override { ++connects; }
    void OnDisconnected() override { ++disconnects; }
};

struct Listener {
    SOCKET listening = INVALID_SOCKET;
    SOCKET accepted = INVALID_SOCKET;

    bool Open(std::uint16_t port) {
        listening = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(port);
        u_long nonBlocking = 1;
        ioctlsocket(listening, FIONBIO, &nonBlocking);
        return bind(listening, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && listen(listening, 4) == 0;
    }
    bool Accept() {
        if (accepted == INVALID_SOCKET) accepted = accept(listening, nullptr, nullptr);
        return accepted != INVALID_SOCKET;
    }
    void Close() {
        if (accepted != INVALID_SOCKET) closesocket(accepted);
        if (listening != INVALID_SOCKET) closesocket(listening);
        accepted = listening = INVALID_SOCKET;
    }
};

// Polls like the game does once per frame until `done` or about 5 s.
template <typename Done> bool Pump(Client& client, Listener& server, Done done) {
    for (int i = 0; i < 500; ++i) {
        server.Accept();
        client.Poll();
        if (done()) return true;
        Sleep(10);
    }
    return false;
}

int failures = 0;
void Check(bool ok, const char* what) {
    std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

} // namespace

int main() {
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
    const std::uint16_t port = 21777;

    for (const bool disableFirst : { false, true }) {
        Client client;
        Listener first, second;
        Check(first.Open(port), "first server listens");
        client.Enable("127.0.0.1", port);
        Check(Pump(client, first, [&] { return client.isConnected && first.accepted != INVALID_SOCKET; }),
              "client connects");

        // Host again: the old server goes away, a new one takes the port, then the client is told to connect.
        first.Close();
        Check(second.Open(port), "second server listens on the same port");
        if (disableFirst) client.Disable();
        client.Enable("127.0.0.1", port);

        const bool reached = Pump(client, second, [&] { return client.isConnected && second.accepted != INVALID_SOCKET; });
        if (disableFirst) {
            Check(reached, "with Disable() first the client reaches the new server");
        } else {
            Check(!reached && !client.isEnabled, "without Disable() the client ends up disconnected (the bug)");
        }
        client.Disable();
        second.Close();
    }

    std::printf(failures ? "ZO NET TESTS FAILED\n" : "ALL ZO NET TESTS PASSED\n");
    return failures ? 1 : 0;
}
