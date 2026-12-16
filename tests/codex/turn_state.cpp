#include "../../shared/CodexTurnState.hpp"
#include <cassert>
#include <string>

int main() {
    using Phase = CodexPhase;
    CodexTurnState state;
    assert(state.frame(0).phase == Phase::Idle);
    state.preview(0);
    assert(state.frame(0).phase == Phase::Working);
    assert(state.frame(CodexFrame::WorkCycleDuration).phase == Phase::Finishing);
    assert(state.frame(CodexFrame::WorkCycleDuration + CodexFrame::FinishDuration).phase == Phase::Idle);

    // Independent sessions, overlapping turns and duplicate notifications.
    state.preview(10);
    assert(state.receive("start a:1", 11));
    assert(state.receive("start a:1", 12));
    assert(state.receive("start a:2", 13));
    assert(state.receive("start ab:1", 14));
    state.preview(15);
    assert(state.frame(15).elapsed == 4);
    assert(state.receive("stop a:1", 16));
    assert(state.receive("stop a:1", 17));
    assert(state.frame(17).phase == Phase::Working);
    assert(state.receive("close a", 18));
    assert(state.frame(18).phase == Phase::Working);
    assert(state.receive("stop ab:1", 19));
    assert(state.frame(19).phase == Phase::Finishing);
    assert(state.frame(19 + CodexFrame::FinishDuration).phase == Phase::Idle);

    // Only successful completion of the last turn shows the check mark.
    assert(state.receive("start a:1", 21));
    assert(state.receive("start b:1", 22));
    assert(state.receive("interrupt a:1", 23));
    assert(state.frame(23).phase == Phase::Working);
    assert(state.receive("interrupt b:1", 24));
    assert(state.frame(24).phase == Phase::Idle);
    assert(state.receive("start a:3", 25));
    assert(state.receive("close a", 26));
    assert(state.frame(26).phase == Phase::Idle);

    for (auto message : {"", "start", "unknown a:b", "start a", "stop :b", "interrupt a:",
                         "close a:b", "close ", "start a:b:c", "start a:b\n", "start a:b c"}) {
        assert(!state.receive(message, 30));
    }
    const std::string id(100, 'x');
    assert(!state.receive("start " + id + "x:y", 30));
    assert(!state.receive("start a:" + id + "x", 30));
    assert(!state.receive(std::string(CodexTurnState::MessageCapacity, 'a'), 30));
    assert(state.frame(30).phase == Phase::Idle);
    assert(state.receive("start " + id + ":" + id, 31));
    state.preview(31 + 6 * 3600 + 1);
    assert(state.frame(31 + 6 * 3600 + 1).elapsed == 0);
    assert(state.frame(31 + 6 * 3600 + 2).phase == Phase::Working);
    assert(state.frame(31 + 6 * 3600 + 8).phase == Phase::Idle);
}
