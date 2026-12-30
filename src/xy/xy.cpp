// Copyright Cashew 3DS Project. GPL-2.0-or-later.
#include "xy.h"

namespace Cashew::XY {
bool Member::Valid() const {
    if (level < 1 || level > 100 || hp < 0 || hp > max_hp || max_hp < 1 || max_hp > 714)
        return false;
    for (const auto& move : moves) {
        if (move.pp < 0 || move.pp > move.max_pp || move.max_pp > 64)
            return false;
    }
    return moves.front().max_pp > 0;
}

void Session::Enter(Scene next) {
    if (scene != next) {
        scene = next;
        ++revision;
    }
}

bool Session::Accepts(Action a, unsigned stamp) const {
    if (stamp != revision)
        return false;
    switch (scene) {
    case Scene::Field: return a == Action::Open;
    case Scene::Menu: return a >= Action::Close && a <= Action::Original;
    case Scene::Commands: return a >= Action::Fight && a <= Action::Switch;
    case Scene::Moves: return a >= Action::Move1 && a <= Action::Back;
    case Scene::Detail: return a == Action::Back;
    default: return false;
    }
}

bool Session::Choose(Action a, unsigned stamp) {
    if (!Accepts(a, stamp))
        return false;
    switch (a) {
    case Action::Open: Enter(Scene::Menu); break;
    case Action::Close: Enter(Scene::Field); break;
    case Action::Fight: Enter(Scene::Moves); break;
    case Action::Back: Enter(scene == Scene::Moves ? Scene::Commands : Scene::Menu); break;
    case Action::Party:
    case Action::Bag:
    case Action::Original:
    case Action::Items:
    case Action::Switch: Enter(Scene::Detail); break;
    default: Enter(Scene::Waiting); break;
    }
    return true;
}
} // namespace Cashew::XY
