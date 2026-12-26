// app/share_link: the WhatsApp invitation address.
#include "app/share_link.h"

#include <cstdio>

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #test); return 1; } } while (0)

int main() {
    CHECK(app::url_encode("aZ09-_.~") == "aZ09-_.~");
    CHECK(app::url_encode("a b&c=d#e%?+") == "a%20b%26c%3Dd%23e%25%3F%2B");
    CHECK(app::url_encode("\xC3\xA9") == "%C3%A9"); // UTF-8, byte by byte
    CHECK(app::whatsapp_url("Viens !", "https://relay.example/join/ab12", false) ==
          "https://wa.me/?text=Viens%20%21%0Ahttps%3A%2F%2Frelay.example%2Fjoin%2Fab12");
    CHECK(app::whatsapp_url("Viens !", "https://relay.example/join/ab12", true) ==
          "whatsapp://send?text=Viens%20%21%0Ahttps%3A%2F%2Frelay.example%2Fjoin%2Fab12");
    CHECK(app::with_version("version : %s", "0.18") == "version : 0.18");
    CHECK(app::with_version("version", "0.18") == "version");
    return 0;
}
