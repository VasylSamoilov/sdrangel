///////////////////////////////////////////////////////////////////////////////////
// Copyright (C) 2026 Vasyl Samoilov                                             //
//                                                                               //
// This program is free software; you can redistribute it and/or modify          //
// it under the terms of the GNU General Public License as published by          //
// the Free Software Foundation as version 3 of the License, or                  //
// (at your option) any later version.                                           //
//                                                                               //
// This program is distributed in the hope that it will be useful,               //
// but WITHOUT ANY WARRANTY; without even the implied warranty of                //
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the                  //
// GNU General Public License V3 for more details.                               //
//                                                                               //
// You should have received a copy of the GNU General Public License             //
// along with this program. If not, see <http://www.gnu.org/licenses/>.          //
///////////////////////////////////////////////////////////////////////////////////

// The library of the SIP calls as the build found it: its version, and its event loop with a
// datagram sent to itself on the loopback (what the SIP leg runs on), ended by the reply or a
// timeout.

#include <cstdio>
#include <cstring>

#include <re.h>

static int g_failures = 0;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++; \
        } \
    } while (0)

struct Loop
{
    bool received = false;
    bool timedOut = false;
    char text[64] = {0};
};

static void onReceive(const struct sa *, struct mbuf *mb, void *arg)
{
    Loop *loop = static_cast<Loop *>(arg);
    const size_t n = mbuf_get_left(mb) < sizeof(loop->text) - 1 ? mbuf_get_left(mb) : sizeof(loop->text) - 1;
    std::memcpy(loop->text, mbuf_buf(mb), n);
    loop->received = true;
    re_cancel();
}

static void onTimeout(void *arg)
{
    static_cast<Loop *>(arg)->timedOut = true;
    re_cancel();
}

int main()
{
    const char *version = sys_libre_version_get();
    std::printf("libre %s\n", version);
    CHECK(version && std::strncmp(version, "4.", 2) == 0);

    CHECK(libre_init() == 0);
    struct sa local;
    sa_set_str(&local, "127.0.0.1", 0);
    struct udp_sock *socket = nullptr;
    Loop loop;
    CHECK(udp_listen(&socket, &local, onReceive, &loop) == 0);
    CHECK(udp_local_get(socket, &local) == 0);

    struct mbuf *mb = mbuf_alloc(64);
    mbuf_write_str(mb, "OPTIONS sip:test SIP/2.0");
    mb->pos = 0;
    CHECK(udp_send(socket, &local, mb) == 0);
    mem_deref(mb);

    struct tmr timer;
    tmr_init(&timer);
    tmr_start(&timer, 2000, onTimeout, &loop);
    re_main(nullptr);
    tmr_cancel(&timer);

    CHECK(loop.received && !loop.timedOut);
    CHECK(std::strcmp(loop.text, "OPTIONS sip:test SIP/2.0") == 0);
    std::printf("loopback datagram: %s\n", loop.received ? loop.text : "(none)");

    mem_deref(socket);
    libre_close();

    if (g_failures == 0) {
        std::printf("all libre tests passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
