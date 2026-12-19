#include "DataEngine.hpp"
#include "ReferenceScenario.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <map>

namespace {

int integerArgument(int argc, char** argv, const char* name, int fallback) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) return std::atoi(argv[i + 1]);
    }
    return fallback;
}

const char* stringArgument(int argc, char** argv, const char* name, const char* fallback) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], name) == 0) return argv[i + 1];
    }
    return fallback;
}

data_engine::Command commandForFrame(int frame) {
    data_engine::Command command;
    command.moveX = frame < 80 ? 0.25f : 0.0f;
    command.moveZ = frame < 120 ? 0.70f : 0.0f;
    command.lookX = frame < 30 ? 0.35f : 0.0f;
    command.vacuum = frame >= 90 && frame < 150;
    command.sprint = frame < 60;
    command.jump = frame == 12;
    command.melee = frame == 72;
    command.shoot = frame == 170;
    return command;
}


int interactive() {
    using namespace data_engine;
    DataEngine engine;
    std::map<int, DataEngine::Checkpoint> checkpoints;
    engine.startGeneratedScenario(424242, 3);

    auto observe = [&]() {
        const auto o = engine.observe();
        const auto& p = engine.authoritativeState().player;
        std::printf(
            "{\"ok\":true,\"frame\":%d,\"room\":%d,"
            "\"souls\":%d,\"battery\":%.9g,"
            "\"position\":[%.9g,%.9g,%.9g],"
            "\"velocity\":[%.9g,%.9g,%.9g],"
            "\"dead\":%s,\"digest\":\"%s\"}\n",
            o.frame, o.room, o.souls, p.battery,
            p.pos.x, p.pos.y, p.pos.z,
            p.vel.x, p.vel.y, p.vel.z,
            o.dead ? "true" : "false",
            o.stateDigest.c_str());
    };

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        if (op == "quit") break;

        if (op == "observe") {
            observe();
        } else if (op == "generate") {
            int seed, room;
            if (in >> seed >> room) {
                engine.startGeneratedScenario(seed, room);
                observe();
            } else std::puts("{\"ok\":false}");
        } else if (op == "checkpoint") {
            int id;
            if (in >> id) {
                checkpoints.insert_or_assign(id, engine.checkpoint());
                std::puts("{\"ok\":true}");
            } else std::puts("{\"ok\":false}");
        } else if (op == "restore") {
            int id;
            if (in >> id && checkpoints.count(id)) {
                engine.restore(checkpoints.at(id));
                observe();
            } else std::puts("{\"ok\":false}");
        } else if (op == "step") {
            int ticks;
            Command c;
            if (in >> ticks >> c.moveX >> c.moveZ
                   >> c.lookX >> c.lookY
                   >> c.vacuum >> c.sprint >> c.jump
                   >> c.melee >> c.shoot >> c.cameraToggle
                   && ticks >= 0) {
                for (int i = 0; i < ticks; ++i)
                    engine.step(c);
                observe();
            } else std::puts("{\"ok\":false}");

        } else if (op == "read") {
            const auto& w = engine.authoritativeState();
            std::string field;
            in >> field;

            auto vec = [](const Vec3& v) {
                std::printf("[%.9g,%.9g,%.9g]", v.x,v.y,v.z);
            };

            if (field == "targets") {
                std::printf("{\"ok\":true,\"targets\":[");
                bool first = true;
                for (size_t i=0; i<w.targets.size(); ++i) {
                    const auto& t = w.targets[i];
                    if (!t.alive && !t.slurpable) continue;
                    std::printf("%s{\"id\":%zu,\"position\":",
                                first?"":",",i);
                    vec(t.pos);
                    std::printf(",\"velocity\":");
                    vec(t.vel);
                    std::printf(
                        ",\"alive\":%s,\"armor\":%.9g,"
                        "\"health\":%.9g,\"yaw\":%.9g,"
                        "\"visibility\":%.9g,\"pitch_q\":%d,"
                        "\"roll_q\":%d,\"head_yaw_q\":%d,"
                        "\"head_pitch_q\":%d,\"contacts_q\":%u}",
                        t.alive?"true":"false",t.armor,t.health,
                        t.visualYaw,t.visibility,
                        int(t.bodyPitchQuantized),
                        int(t.bodyRollQuantized),
                        int(t.headYaw),int(t.headPitch),
                        unsigned(t.footContactNibbles));
                    first=false;
                }
                std::puts("]}");
            } else if (field == "colliders") {
                std::printf("{\"ok\":true,\"colliders\":[");
                for (int i=0;i<w.roomColliderCount;++i) {
                    const auto& c=w.roomColliders[i];
                    std::printf(
                        "%s{\"id\":%d,\"min\":[%.9g,%.9g,%.9g],"
                        "\"max\":[%.9g,%.9g,%.9g]}",
                        i?",":"",i,c.minX,c.bottomY,c.minZ,
                        c.maxX,c.topY,c.maxZ);
                }
                std::puts("]}");
            } else if (field == "phone") {
                const auto& t=w.phoneTransform;
                std::printf("{\"ok\":true,\"position\":");
                vec(t.position);
                std::printf(",\"center\":"); vec(t.screenCenter);
                std::printf(",\"right\":"); vec(t.screenRight);
                std::printf(",\"up\":"); vec(t.screenUp);
                std::printf(",\"normal\":"); vec(t.screenNormal);
                std::printf(",\"pull\":"); vec(t.vacuumPullPoint);
                std::puts("}");
            } else if (field == "random") {
                std::printf(
                    "{\"ok\":true,\"seed\":%d,\"state\":%u}\n",
                    w.roomSeed,w.flowerRandomState);
            } else {
                std::puts("{\"ok\":false,\"error\":\"unknown field\"}");
            }
        } else if (op == "events") {
            std::printf("{\"ok\":true,\"events\":[");
            bool first = true;
            for (const auto& e : engine.events()) {
                std::printf(
                    "%s{\"event\":\"%s\",\"frame\":%d,\"value\":%d}",
                    first ? "" : ",",
                    DataEngine::eventName(e.type), e.frame, e.value);
                first = false;
            }
            std::puts("]}");
        } else {
            std::puts("{\"ok\":false,\"error\":\"unknown operation\"}");
        }
        std::fflush(stdout);
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::strcmp(argv[1], "--interactive") == 0)
        return interactive();

    const int seed = integerArgument(argc, argv, "--seed", 424242);
    const int room = integerArgument(argc, argv, "--room", 3);
    const int frames = integerArgument(argc, argv, "--frames", 240);
    const char* scenario = stringArgument(argc, argv, "--scenario", "deterministic-input-v1");
    if (frames < 0) {
        std::fprintf(stderr, "DATA_ENGINE_REFERENCE_FAIL reason=invalid_frames\n");
        return 2;
    }

    data_engine::DataEngine engine;
    if (std::strcmp(scenario, "complete-loop-v1") == 0) {
        data_engine::DataEngine replay;
        const bool completed = data_engine::ReferenceScenario::runCompleteLoop(engine, seed, room);
        const bool replayed = data_engine::ReferenceScenario::runCompleteLoop(replay, seed, room);
        const bool identical = completed && replayed && engine.observe() == replay.observe() &&
                               engine.events() == replay.events();
        std::printf(
            "{\"type\":\"manifest\",\"engine_schema\":1,\"contract_schema\":%d,"
            "\"contract_digest\":\"%s\",\"scenario\":\"complete-loop-v1\","
            "\"seed\":%d,\"room\":%d}\n",
            data_engine::EngineContract::schema, data_engine::DataEngine::contractDigest().c_str(), seed, room);
        for (const data_engine::Event& event : engine.events()) {
            std::printf("{\"type\":\"event\",\"event\":\"%s\",\"frame\":%d,\"value\":%d}\n",
                        data_engine::DataEngine::eventName(event.type), event.frame, event.value);
        }
        const data_engine::Observation final = engine.observe();
        std::printf("DATA_ENGINE_COMPLETE_LOOP_%s frame=%d room=%d digest=%s events=%zu replay_identical=%d\n",
                    identical ? "OK" : "FAIL", final.frame, final.room, final.stateDigest.c_str(),
                    engine.events().size(), identical ? 1 : 0);
        return identical ? 0 : 1;
    }
    if (std::strcmp(scenario, "deterministic-input-v1") != 0) {
        std::fprintf(stderr, "DATA_ENGINE_REFERENCE_FAIL reason=unknown_scenario scenario=%s\n", scenario);
        return 2;
    }
    engine.startGeneratedScenario(seed, room);
    std::printf(
        "{\"type\":\"manifest\",\"engine_schema\":1,\"contract_schema\":%d,"
        "\"contract_digest\":\"%s\",\"scenario\":\"deterministic-input-v1\","
        "\"seed\":%d,\"room\":%d,\"frames\":%d}\n",
        data_engine::EngineContract::schema, data_engine::DataEngine::contractDigest().c_str(),
        seed, room, frames);

    for (int frame = 0; frame < frames; ++frame) {
        const data_engine::Observation observation = engine.step(commandForFrame(frame));
        if ((frame + 1) % 60 == 0 || frame + 1 == frames) {
            std::printf(
                "{\"type\":\"observation\",\"frame\":%d,\"room\":%d,"
                "\"souls\":%d,\"started\":%s,\"dead\":%s,\"state_digest\":\"%s\"}\n",
                observation.frame, observation.room, observation.souls,
                observation.started ? "true" : "false", observation.dead ? "true" : "false",
                observation.stateDigest.c_str());
        }
    }
    for (const data_engine::Event& event : engine.events()) {
        std::printf("{\"type\":\"event\",\"event\":\"%s\",\"frame\":%d,\"value\":%d}\n",
                    data_engine::DataEngine::eventName(event.type), event.frame, event.value);
    }
    const data_engine::Observation final = engine.observe();
    std::printf("DATA_ENGINE_REFERENCE_OK frame=%d digest=%s events=%zu\n",
                final.frame, final.stateDigest.c_str(), engine.events().size());
    return 0;
}
