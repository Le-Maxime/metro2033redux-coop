// Self-check for what the LAN search takes from the network. Exit code 0 = fine.
#undef NDEBUG
#include <cassert>

#include "../src/lan.cpp"

namespace metro_coop {
static CoopStatus g_status;
CoopStatus coop_status() { return g_status; }
bool steam_in_lobby() { return false; }

static void check() {
    Packet p = {};
    memcpy(p.magic, kAnswer, 8);
    p.protocol = kCoopProtocol;
    p.id = 7;
    p.port = 1000;
    p.players = 2 | 3 << 4;
    set_text(p.level, "l04_riga");
    set_text(p.name, "Artyom");
    uint32_t id = 0;
    LanGame g;
    auto parse = [&](const Packet& packet, int len = sizeof(Packet)) {
        char data[sizeof(Packet) + 1] = {};
        memcpy(data, &packet, sizeof(packet));
        return parse_answer(data, len, "10.0.0.5", id, g);
    };
    assert(parse(p) && id == 7 && g.address == "10.0.0.5" && g.name == "Artyom" && g.level == "l04_riga" && g.players == 2 && g.places == 3 && !g.loading);

    Packet q = p;
    q.port = 1002;
    assert(parse(q) && g.address == "10.0.0.5:1002");
    for (int len : {0, 7, 13, 14, (int)sizeof(p) - 1, (int)sizeof(p) + 1}) assert(!parse(p, len));
    q = p; q.magic[0] = 'X'; assert(!parse(q));
    q = p; q.port = 0; assert(!parse(q));
    q = p; q.players = 0; assert(!parse(q));
    q = p; q.players = 4 | 3 << 4; assert(!parse(q));
    q = p; q.players = 1 | 1 << 4; assert(!parse(q));
    q = p; memset(q.name, 'a', sizeof(q.name)); assert(!parse(q));  // not terminated
    q = p; q.level[3] = '\n'; assert(!parse(q));
    q = p; q.name[0] = '\xFF'; assert(!parse(q));  // not UTF-8
    q = p; q.protocol = kCoopProtocol + 1;  // another version of the mod, whatever its packet looks like
    assert(parse(q, 14) && !g.compatible && g.name.empty() && g.level.empty() && g.address == "10.0.0.5");

    char cut[32] = {};
    set_text(cut, std::string(30, 'a') + "\xC3\xA9");  // the last character needs two bytes, only one fits
    assert(strlen(cut) == 30);
    g_name = "\xE9";  // an ini file saved in another encoding
    assert(lan_player_name().empty());
    g_name = std::string(30, 'a') + "\xC3\xA9";
    assert(lan_player_name() == std::string(30, 'a'));

    // the name above the partner's head comes from the other game
    assert(lan_name_ok("") && lan_name_ok("Artyom") && lan_name_ok(std::string(31, 'a')) && lan_name_ok("\xC3\x89va"));
    for (const std::string& bad : {std::string(32, 'a'), std::string("a\nb"), std::string("\xE9"), std::string("a\0b", 3)}) assert(!lan_name_ok(bad));

    assert(epic_name(L"\"E:\\Epic Games\\metro.exe\" -AUTH_TYPE=exchangecode -epicusername=\"Artyom \u00C9va\" -epicuserid=1") == "Artyom \xC3\x89va");
    assert(epic_name(L"metro.exe -epicusername=Artyom -epiclocale=en") == "Artyom" && epic_name(L"metro.exe -epicusername=").empty() && epic_name(L"metro.exe").empty());

    // the way to a host in this PC and back takes less than 1 ms: 1 is shown. A busy PC may need more, not the 50 that waiting for frames makes
    assert(lan_ping() == -1);
    g_status.host = true;  // answers here, too
    lan_init("Artyom", 1000);
    lan_ping_to(htonl(INADDR_LOOPBACK));
    for (int i = 0; i < 400 && lan_ping() < 0; ++i) Sleep(10);
    assert(lan_ping() >= 1 && lan_ping() < 20);
    lan_ping_to(0);
    assert(lan_ping() == -1);
}
}  // namespace metro_coop

int main() { metro_coop::check(); }
