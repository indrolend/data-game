#include <cstdio>
#include <string>

#include "AgentPlaytestProtocol.hpp"

int main() {
    using namespace agent_playtest;
    const auto step = parseCommand("step frames=120 moveX=-1 moveZ=0.25 lookX=400 sprint=on jump=1");
    const bool accepted = step.kind == CommandKind::Step && step.step.frames == 120
        && step.step.moveX == -1.0f && step.step.moveZ == 0.25f
        && step.step.lookX == 400.0f && step.step.sprint && step.step.jump;
    const bool controls = parseCommand("observe").kind == CommandKind::Observe
        && parseCommand("reset").kind == CommandKind::Reset
        && parseCommand("quit").kind == CommandKind::Quit;
    const auto hold = parseCommand("menu down 28");
    const bool menu = hold.kind == CommandKind::Menu && hold.menu == MenuInput::Down
        && hold.menuFrames == 28 && parseCommand("menu scroll-up").menu == MenuInput::ScrollUp
        && parseCommand("state").kind == CommandKind::State
        && !parseCommand("step capture=off").step.capture
        && parseCommand("step").step.capture;
    const auto key = parseCommand("key grave press");
    const bool keyboard = key.kind == CommandKind::Key
        && key.key == "grave" && key.keyAction == "press"
        && parseCommand("key down repeat").kind == CommandKind::Key
        && parseCommand("key down release").kind == CommandKind::Key
        && parseCommand("key invalid press").kind == CommandKind::Invalid
        && parseCommand("key grave invalid").kind == CommandKind::Invalid
        && parseCommand("key grave").kind == CommandKind::Invalid
        && parseCommand("key grave press extra").kind == CommandKind::Invalid
        && parseCommand("key c press").kind == CommandKind::Key
        && parseCommand("key v press").kind == CommandKind::Key
        && parseCommand("codec function sacrifice").kind == CommandKind::Codec
        && parseCommand("codec").kind == CommandKind::Invalid;
    const bool schema = SchemaVersion == 4;
    const bool rejected = parseCommand("step frames=0").kind == CommandKind::Invalid
        && parseCommand("step frames=121").kind == CommandKind::Invalid
        && parseCommand("step moveX=nan").kind == CommandKind::Invalid
        && parseCommand("step moveX=2").kind == CommandKind::Invalid
        && parseCommand("step jump=maybe").kind == CommandKind::Invalid
        && parseCommand("step frames=1 frames=2").kind == CommandKind::Invalid
        && parseCommand("step shell=whoami").kind == CommandKind::Invalid
        && parseCommand(std::string(MaximumCommandBytes + 1, 'x')).kind == CommandKind::Invalid
        && parseCommand("observe now").kind == CommandKind::Invalid
        && parseCommand("menu up 121").kind == CommandKind::Invalid
        && parseCommand("menu down 1.5").kind == CommandKind::Invalid
        && parseCommand("menu confirm 2").kind == CommandKind::Invalid
        && parseCommand("menu back extra").kind == CommandKind::Invalid;
    if (!accepted || !controls || !menu || !rejected || !schema || !keyboard) {
        std::fprintf(stderr, "AGENT_PLAYTEST_PROTOCOL_FAIL\n");
        return 1;
    }
    std::printf("AGENT_PLAYTEST_PROTOCOL_OK schema=%d max_frames=%d shell=ABSENT bounds=STRICT\n",
        SchemaVersion, MaximumStepFrames);
    return 0;
}
