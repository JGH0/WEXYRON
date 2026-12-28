// Undead co-op network sync regression test.
//
// Runs a real NetworkServer in-process and two real Game clients on it:
// both enter Undead mode, the lowest-id client becomes host, its enemy
// snapshots reach the peer, and the peer's hits travel back to the host and
// change the authoritative enemy health.

#include "core/game.hpp"
#include "network/network.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static const float kDt = 1.0f / 60.0f;
static const uint16_t kPort = 32125;

static bool connectClient(Game& game, NetworkServer& server) {
    game.serverAddressForTest("127.0.0.1", kPort);
    if (!game.connectToServer("127.0.0.1", kPort)) return false;
    for (int i = 0; i < 600; ++i) {
        game.debugPumpFrame();
        server.update(kDt);
        if (game.isConnectedToServer()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

static void exchangeFrame(Game& a, Game& b, NetworkServer& server) {
    a.debugStepForTest(1, kDt);
    server.update(kDt);
    b.debugStepForTest(1, kDt);
    server.update(kDt);
}

int main() {
    NetworkServer server;
    // Minimal server_main behaviour needed for discovery of the other player:
    // cache the latest input position and broadcast the authoritative state.
    server.onPlayerInput = [&server](uint32_t id, const PlayerInputPacket& input) {
        ServerPlayer* p = server.getPlayer(id);
        if (!p) return;
        p->position = glm::vec3(input.posX, input.posY - 1.6f, input.posZ);
        p->yaw = input.yaw;
        p->pitch = input.pitch;
        p->isDead = !input.alive;
        p->health = input.alive ? 100.0f : 0.0f;
        server.broadcastPlayerStateToMap(id, p->mapName, p->position,
                                         glm::vec3(0.0f), p->yaw, p->pitch,
                                         p->health, p->isDead);
    };
    if (!server.start(kPort)) {
        std::printf("FAIL: could not start in-process test server\n");
        return 1;
    }
    server.setMaxPlayers(8);

    Game a(800, 600);
    a.init();
    if (!connectClient(a, server)) {
        std::printf("FAIL: client A connect (%s)\n", a.getServerConnectError().c_str());
        a.cleanup();
        server.stop();
        return 1;
    }

    Game b(800, 600);
    b.init();
    if (!connectClient(b, server)) {
        std::printf("FAIL: client B connect (%s)\n", b.getServerConnectError().c_str());
        a.cleanup();
        b.cleanup();
        server.stop();
        return 1;
    }

    CHECK(a.debugStartMapWithModeForTest("large.map", Game::UNDEAD));
    CHECK(b.debugStartMapWithModeForTest("large.map", Game::UNDEAD));

    // Let both clients send input / receive PlayerState so each knows the
    // other player id, then verify the deterministic host election.
    for (int i = 0; i < 180; ++i) exchangeFrame(a, b, server);
    glm::vec3 remoteFeet;
    const bool aSeesB = a.debugRemotePlayerFeetForTest(b.debugClientId(), remoteFeet);
    const bool bSeesA = b.debugRemotePlayerFeetForTest(a.debugClientId(), remoteFeet);
    CHECK(aSeesB);
    CHECK(bSeesA);
    CHECK(a.debugClientId() < b.debugClientId());
    CHECK(a.debugUndeadIsHostForTest());
    CHECK(!b.debugUndeadIsHostForTest());
    CHECK(a.debugUndeadHostIdForTest() == a.debugClientId());
    CHECK(b.debugUndeadHostIdForTest() == a.debugClientId());

    // Hold host intermission open, spawn a walker on the host and stream the
    // snapshot to the peer.
    a.debugSetUndeadIntermissionForTest(1000.0f);
    b.debugSetUndeadIntermissionForTest(1000.0f);
    a.debugStepForTest(2, kDt);
    b.debugStepForTest(2, kDt);
    a.debugSpawnUndeadForTest(undead::WALKER, glm::vec3(6.0f, 0.0f, 6.0f));
    for (int i = 0; i < 30; ++i) exchangeFrame(a, b, server);

    CHECK(a.debugUndeadAliveForTest() == 1);
    CHECK(b.debugUndeadAliveForTest() == 1);
    CHECK(b.debugEnemyKindForTest(0) == static_cast<int>(undead::WALKER));
    CHECK(std::fabs(b.debugEnemyHealthForTest(0) - 80.0f) < 0.5f);

    // Peer damage: B hits the synced enemy; host health must change through
    // PACKET_UNDEAD_ACTION, while B gets immediate local feedback.
    const float hostHealthBefore = a.debugEnemyHealthForTest(0);
    const float peerHealthBefore = b.debugEnemyHealthForTest(0);
    b.debugDamageEnemyForTest(0, 30.0f);
    CHECK(std::fabs(b.debugEnemyHealthForTest(0) - (peerHealthBefore - 30.0f)) < 0.01f);
    for (int i = 0; i < 8; ++i) exchangeFrame(a, b, server);
    CHECK(std::fabs(a.debugEnemyHealthForTest(0) - (hostHealthBefore - 30.0f)) < 0.5f);

    // Peer kill: host receives the lethal hit and runs the authoritative
    // death, while the peer receives the permanent death snapshot.
    const int peerMoneyBefore = b.debugMoneyForTest();
    b.debugDamageEnemyForTest(0, 999.0f);
    for (int i = 0; i < 40; ++i) exchangeFrame(a, b, server);
    CHECK(a.debugEnemyHealthForTest(0) <= 0.0f);
    CHECK(b.debugMoneyForTest() >=
          std::min(economy::kMaxMoney,
                   peerMoneyBefore + undead::def(undead::WALKER).reward));
    CHECK(a.debugUndeadAliveForTest() == 0);
    CHECK(b.debugUndeadAliveForTest() == 0);

    a.cleanup();
    b.cleanup();
    server.stop();
    std::printf(failures ? "UNDEAD COOP TEST: %d FAILURES\n"
                         : "UNDEAD COOP TEST: ALL OK\n", failures);
    return failures ? 1 : 0;
}
