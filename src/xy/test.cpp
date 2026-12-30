// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "xy.h"
#include "garc.h"
#include "pk6.h"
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
        mon.species = 650; mon.item = 1; mon.level = 11; mon.hp = 32; mon.max_hp = 33; mon.status = 0;
        mon.moves = {33, 45, 22, 0}; mon.pp = {35, 40, 25, 0}; mon.nickname = "Chespin"; mon.trainer = "Alan";
        const std::uint32_t ec = 0x1234567u + (k << 13);
        std::array<std::uint8_t, kBoxSize> box{};
        std::array<std::uint8_t, kStatsSize> stats{};
        EncodePK6ForTest(mon, ec, box, stats);
        const auto back = DecodePK6(box, stats);
        CHECK(back && back->species == 650 && back->level == 11 && back->hp == 32 && back->max_hp == 33);
        CHECK(back->moves[1] == 45 && back->pp[2] == 25 && back->nickname == "Chespin" && back->trainer == "Alan");
        auto bad = box; bad[100] ^= 1;
        CHECK(!DecodePK6(bad, stats));
    }
    {
        std::array<std::uint8_t, kBoxSize> empty{};
        std::array<std::uint8_t, kStatsSize> st{};
        CHECK(!DecodePK6(empty, st));
    }
    std::puts("XY native: scene, input, party, GARC and PK6 tests passed");
}
