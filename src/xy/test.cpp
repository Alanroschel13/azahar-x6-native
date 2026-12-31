// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "xy.h"
#include "garc.h"
#include "pk6.h"
#include "save6.h"
#include <algorithm>
#include <cstdio>
#include <vector>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Failed at line %d: %s\n", __LINE__, #x); return 1; } } while (0)
int main() {
    using namespace Cashew::XY;
    CHECK(Supported(0x0004000000055D00));
    CHECK(Supported(0x0004000000055E00));
    CHECK(!Supported(0x000400000011C400));
    Session s;
    s.Enter(Scene::Field);
    CHECK(s.Choose(Action::Open, s.revision));
    CHECK(s.Choose(Action::Party, s.revision));
    CHECK(s.Choose(Action::Back, s.revision));
    CHECK(s.Choose(Action::Close, s.revision));
    s.Enter(Scene::Commands);
    const auto stamp = s.revision;
    CHECK(s.Choose(Action::Fight, stamp));
    CHECK(!s.Choose(Action::Move1, stamp));
    CHECK(s.Choose(Action::Back, s.revision));
    CHECK(s.Choose(Action::Fight, s.revision));
    CHECK(s.Choose(Action::Move3, s.revision));
    CHECK(!s.Choose(Action::Move3, s.revision));
    CHECK(s.scene == Scene::Waiting);
    Member m{7, 17, 26, {{{34,35}}}};
    CHECK(m.Valid());
    m.hp = 27;
    CHECK(!m.Valid());
    m.hp = 17;
    m.moves[0].pp = 36;
    CHECK(!m.Valid());
    // Synthetic one-file archive with sparse variants and four-byte alignment.
    std::vector<std::uint8_t> a(104);
    auto tag = [&](unsigned at, const char* name) { std::copy_n(name, 4, a.begin()+at); };
    tag(0,"CRAG"); a[4]=28; a[12]=4; a[16]=96; a[20]=104;
    tag(28,"OTAF"); a[32]=16; a[36]=1;
    tag(44,"BTAF"); a[48]=40; a[52]=2; a[56]=5;
    a[64]=4; a[68]=2; a[72]=4; a[76]=8; a[80]=3;
    tag(84,"BMIF"); a[88]=12; a[92]=8; a[100]=99;
    CHECK(File(a,0)->size()==2);
    CHECK(!File(a,0,1));
    CHECK(File(a,0,2)->front()==99);
    CHECK(!File(a,1));
    for (unsigned i=0;i<a.size();++i) CHECK(!File(Bytes(a).first(i),0));
    {
        const auto sum = Inspect(a);
        CHECK(sum && sum->files == 1 && sum->entries.size() == 1);
        CHECK(sum->entries[0].variants == 2 && sum->entries[0].first_size == 2 && sum->data_bytes == 5);
        for (unsigned i = 0; i < a.size(); ++i) CHECK(!Inspect(Bytes(a).first(i)));
    }
    a[80]=5;
    CHECK(!File(a,0,2));
    CHECK(!Inspect(a));
    // PK6: ida e volta em todas as 24 ordens de bloco, e recusa de dados alterados
    for (std::uint32_t k = 0; k < 24; ++k) {
        PartyMon mon;
        mon.pp_ups = {1, 3, 2, 0};
        mon.shiny = k % 2;
        mon.species = 650; mon.item = 1; mon.level = 11; mon.hp = 32; mon.max_hp = 33; mon.status = 0;
        mon.moves = {33, 45, 22, 0}; mon.pp = {35, 40, 25, 0}; mon.nickname = "Chespin"; mon.trainer = "Alan"; mon.ability = 65; mon.nature = 3; mon.stats = {21, 22, 16, 13, 15};
        const std::uint32_t ec = 0x1234567u + (k << 13);
        std::array<std::uint8_t, kBoxSize> box{};
        std::array<std::uint8_t, kStatsSize> stats{};
        EncodePK6ForTest(mon, ec, box, stats);
        const auto back = DecodePK6(box, stats);
        CHECK(back && back->species == 650 && back->level == 11 && back->hp == 32 && back->max_hp == 33);
        CHECK(back->pp_ups == mon.pp_ups && back->characteristic == (ec % 6) * 5);
        CHECK(back->shiny == mon.shiny);
        CHECK(back->moves[1] == 45 && back->pp[2] == 25 && back->nickname == "Chespin" && back->trainer == "Alan");
        CHECK(back->ability == 65 && back->nature == 3 && back->stats[0] == 21 && back->stats[4] == 15);
        auto bad = box; bad[100] ^= 1;
        CHECK(!DecodePK6(bad, stats));
    }
    {
        std::array<std::uint8_t, kBoxSize> empty{};
        std::array<std::uint8_t, kStatsSize> st{};
        CHECK(!DecodePK6(empty, st));
    }
    // Bolsa, Pokédex e nome no save
    {
        std::vector<std::uint8_t> item(kMyItemSize, 0);
        CHECK(!ParseBag(item)); // vazia não conta como Bolsa
        auto put = [&](std::size_t at, unsigned v) { item[at] = v & 255; item[at + 1] = v >> 8; };
        put(0x000, 4); put(0x002, 10);   // 10 Poké Balls
        put(0x968, 17); put(0x96A, 5);   // 5 Potions
        auto bag = ParseBag(item);
        CHECK(bag && (*bag)[0].size() == 1 && (*bag)[0][0].count == 10 && (*bag)[3][0].id == 17);
        put(0x004, 900);                 // item que não existe
        put(0x006, 1);
        CHECK(!ParseBag(item));
        put(0x004, 0); put(0x006, 3);    // espaço vazio com quantidade
        CHECK(!ParseBag(item));
        std::vector<std::uint8_t> dex(kZukanSize, 0);
        CHECK(!ParseDex(dex));
        dex[0x68] = 1;                   // Bulbasaur visto
        dex[0x8 + 0] |= 2;               // Ivysaur capturado sem ter sido visto
        CHECK(!ParseDex(dex));
        dex[0x68] |= 2;
        auto d = ParseDex(dex);
        CHECK(d && (*d)[1] == 1 && (*d)[2] == 2 && (*d)[3] == 0);
        std::vector<std::uint8_t> st(kMyStatusSize, 0);
        st[0x48] = 'A'; st[0x4A] = 'l'; st[0x4C] = 0xE3; st[0x4E] = 'n';
        CHECK(TrainerName(st) == "Al\xc3\xa3n");
    }
    std::puts("XY native: scene, input, party, GARC, PK6 and save tests passed");
}
