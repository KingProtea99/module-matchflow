// Match flow module tests: phases, rounds, score limit, elimination with teams, co-op wins and losses
#include "matchflow/sim/MatchFlowSystem.h"

#include "mealkit/core/Composition.h"
#include "mealkit/sim/Pool.h"

#include <cstdio>

static int g_failed = 0;
#define CHECK(x)                                                                                                       \
    do {                                                                                                               \
        if (!(x)) {                                                                                                    \
            std::printf("%s(%d): FAIL %s\n", __FILE__, __LINE__, #x);                                                  \
            ++g_failed;                                                                                                \
        }                                                                                                              \
    } while (0)

// The registered system: composition says `kind Match`, the game writes who is there, events come out of the step
static void composedMatch() {
    namespace systems = mealkit::systems;
    struct Parts {
        systems::ComponentStore parts;
    };
    systems::Composition composition;
    std::vector<std::string> errors;
    CHECK(systems::parseComposition(
        "@format compose 1\nkind Match\n  use matchflow\n    minPlayers 2\n    rounds 1\n    roundLength 10\n  use screens\norder\n  matchflow\n",
        "t", composition, errors));
    Parts state;
    systems::Runner runner;
    // `screens` is a view system of another module: this build has only matchflow, so setup must name it
    CHECK(!runner.setup(composition, {}, state.parts, errors) && !errors.empty());
    composition.kinds[0].uses.pop_back();
    errors.clear();
    CHECK(runner.setup(composition, {}, state.parts, errors) && errors.empty());
    auto* match = state.parts.edit<matchflow::Match>(systems::kMatchKind, 0, "matchflow");
    CHECK(match != nullptr);
    if (!match) return;
    match->present = 0b11;
    match->alive = 0b11;
    runner.clearEvents();
    runner.step(state.parts, 1);
    CHECK(match->flow.phase == matchflow::FlowPhase::Playing && match->flow.round == 1); // no countdown: straight in
    CHECK(runner.events().size() == 1 && runner.events()[0].event.event == 1); // roundStart
    runner.clearEvents();
    CHECK(runner.act(state.parts, systems::kMatchKind, mealkit::sim::Id<int>{0, 1}, "matchflow", "finishRound", 0.0f, 2));
    CHECK(match->flow.phase == matchflow::FlowPhase::RoundEnd && match->flow.roundWinner == 0);
}

int main() {
    composedMatch();
    using matchflow::FlowEvent;
    using matchflow::FlowPhase;
    matchflow::MatchRules r;
    r.minPlayers = 2;
    r.countdown = 3;
    r.roundLength = 10;
    r.roundEndDelay = 2;
    r.rounds = 3;
    r.scoreLimit = 5;
    matchflow::MatchPlayer p[2];
    p[0].present = true;
    matchflow::MatchFlow f;
    CHECK(matchflow::startMatchFlow(f, r, 0, p) == FlowEvent::None && f.phase == FlowPhase::Waiting); // one player: wait
    p[1].present = true;
    CHECK(matchflow::advanceMatch(f, r, 1, p) == FlowEvent::CountdownStart);
    CHECK(matchflow::advanceMatch(f, r, 3, p) == FlowEvent::None);
    CHECK(matchflow::advanceMatch(f, r, 4, p) == FlowEvent::RoundStart && f.round == 1);
    p[1].score = 5; // score limit
    CHECK(matchflow::advanceMatch(f, r, 5, p) == FlowEvent::RoundEnd && f.roundWinner == 1 && f.roundWins[1] == 1);
    p[1].score = 0;
    CHECK(matchflow::advanceMatch(f, r, 7, p) == FlowEvent::CountdownStart);
    CHECK(matchflow::advanceMatch(f, r, 10, p) == FlowEvent::RoundStart && f.round == 2);
    CHECK(matchflow::advanceMatch(f, r, 19, p) == FlowEvent::None);
    CHECK(matchflow::advanceMatch(f, r, 20, p) == FlowEvent::RoundEnd && f.roundWinner == matchflow::kNoSide); // time up, 0:0 draw
    CHECK(matchflow::advanceMatch(f, r, 22, p) == FlowEvent::CountdownStart);
    CHECK(matchflow::advanceMatch(f, r, 25, p) == FlowEvent::RoundStart && f.round == 3);
    p[0].score = 2; // time up, player 0 ahead
    CHECK(matchflow::advanceMatch(f, r, 35, p) == FlowEvent::RoundEnd && f.roundWinner == 0);
    CHECK(matchflow::advanceMatch(f, r, 37, p) == FlowEvent::MatchEnd && f.phase == FlowPhase::Results && f.matchWinner == matchflow::kNoSide); // 1:1

    // Elimination with teams: slots 0,2 = side 0, slots 1,3 = side 1; best of 1, no countdown
    matchflow::MatchRules e;
    e.elimination = true;
    e.teamCount = 2;
    matchflow::MatchPlayer q[4];
    for (matchflow::MatchPlayer& x : q) x.present = true;
    CHECK(matchflow::startMatchFlow(f, e, 0, q) == FlowEvent::RoundStart);
    q[1].alive = false;
    CHECK(matchflow::advanceMatch(f, e, 1, q) == FlowEvent::None); // slot 3 still alive
    q[3].alive = false;
    CHECK(matchflow::advanceMatch(f, e, 2, q) == FlowEvent::RoundEnd && f.roundWinner == 0);
    CHECK(matchflow::advanceMatch(f, e, 2, q) == FlowEvent::MatchEnd && f.matchWinner == 0);

    // Co-op: everyone is side 0. The game decides a win (finishRound), time running out or everyone out is a loss
    matchflow::MatchRules c;
    c.coop = true;
    c.elimination = true;
    c.roundLength = 10;
    c.rounds = 3;
    for (matchflow::MatchPlayer& x : q) x.alive = true;
    CHECK(matchflow::matchSide(c, 3) == 0 && matchflow::matchSideCount(c) == 1);
    CHECK(matchflow::startMatchFlow(f, c, 0, q) == FlowEvent::RoundStart);
    q[0].alive = q[1].alive = q[2].alive = false;
    CHECK(matchflow::advanceMatch(f, c, 1, q) == FlowEvent::None); // slot 3 still up
    CHECK(matchflow::finishRound(f, c, 2, 0) == FlowEvent::RoundEnd && f.roundWinner == 0 && f.roundWins[0] == 1);
    CHECK(matchflow::finishRound(f, c, 2, 0) == FlowEvent::None); // only while playing
    CHECK(matchflow::advanceMatch(f, c, 2, q) == FlowEvent::CountdownStart); // no countdown time: the round starts on the next call
    CHECK(matchflow::advanceMatch(f, c, 2, q) == FlowEvent::RoundStart && f.round == 2);
    CHECK(matchflow::advanceMatch(f, c, 12, q) == FlowEvent::RoundEnd && f.roundWinner == matchflow::kNoSide); // time up: lost
    CHECK(matchflow::advanceMatch(f, c, 12, q) == FlowEvent::CountdownStart);
    CHECK(matchflow::advanceMatch(f, c, 12, q) == FlowEvent::RoundStart && f.round == 3);
    q[3].alive = false;
    CHECK(matchflow::advanceMatch(f, c, 13, q) == FlowEvent::RoundEnd && f.roundWinner == matchflow::kNoSide); // everyone out: lost
    CHECK(matchflow::advanceMatch(f, c, 13, q) == FlowEvent::MatchEnd && f.matchWinner == matchflow::kNoSide); // 1 won, 2 lost
    if (g_failed) return 1;
    std::printf("matchflow tests: ok\n");
    return 0;
}
