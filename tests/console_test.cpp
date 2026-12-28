// In-game console regression test: T opens it, commands run in single player,
// Tab completes command/name tokens, errors leave feedback, and /op + /cash
// features actually change gameplay state.

#include "core/game.hpp"
#include "game/undead.hpp"
#include <cmath>
#include <cstdio>
#include <string>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static const float kDt = 1.0f / 60.0f;

static bool contains(const std::string& text, const char* needle) {
    return text.find(needle) != std::string::npos;
}

int main() {
    Game game(800, 600);
    game.init();

    CHECK(game.debugConsoleKey() == GLFW_KEY_T);
    CHECK(game.gameSettings().bindConsole == GLFW_KEY_T);
    // The console binding is configurable through the settings registry.
    game.gameSettings().bindConsole = GLFW_KEY_F6;
    game.applySettingsForTest();
    CHECK(game.debugConsoleKey() == GLFW_KEY_F6);
    game.gameSettings().bindConsole = GLFW_KEY_T;
    game.applySettingsForTest();
    CHECK(game.debugConsoleKey() == GLFW_KEY_T);

    if (!game.debugStartMapWithModeForTest("large.map", Game::UNDEAD)) {
        std::printf("FAIL: could not start undead map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    game.debugSetUndeadIntermissionForTest(1000.0f);

    // Pressing the console key opens the console and blocks gameplay input.
    game.debugStepWithKeysForTest(kDt, {game.debugConsoleKey()});
    CHECK(game.debugConsoleOpenForTest());
    CHECK(!game.debugConsoleInputForTest().size());
    game.debugStepWithKeysForTest(kDt, {});
    CHECK(game.debugConsoleOpenForTest());
    game.debugCloseConsoleForTest();
    CHECK(!game.debugConsoleOpenForTest());

    // Tab completion for commands, subcommands and undead names.
    game.debugOpenConsoleForTest();
    game.debugConsoleSetInputForTest("/und");
    CHECK(game.debugConsoleAutocompleteForTest());
    CHECK(game.debugConsoleInputForTest() == "/undead ");
    game.debugConsoleSetInputForTest("/undead spawn scr");
    CHECK(game.debugConsoleAutocompleteForTest());
    CHECK(game.debugConsoleInputForTest() == "/undead spawn screamer ");
    game.debugConsoleSetInputForTest("/op in");
    CHECK(game.debugConsoleAutocompleteForTest());
    CHECK(game.debugConsoleInputForTest() == "/op infinite ");
    game.debugConsoleSetInputForTest("/op infinite h");
    CHECK(game.debugConsoleAutocompleteForTest());
    CHECK(game.debugConsoleInputForTest() == "/op infinite health ");
    game.debugCloseConsoleForTest();

    // /undead spawn
    const int aliveBeforeSpawn = game.debugUndeadAliveForTest();
    game.debugConsoleRunCommandForTest("/undead spawn screamer");
    CHECK(game.debugUndeadAliveForTest() == aliveBeforeSpawn + 1);
    const int spawned = game.debugLastSpawnedEnemyForTest();
    CHECK(spawned >= 0);
    CHECK(game.debugEnemyKindForTest(spawned) == (int)undead::SCREAMER);
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Spawned SCREAMER"));
    CHECK(!game.debugConsoleOpenForTest());

    // Unknown command / unknown undead give visible feedback.
    game.debugConsoleRunCommandForTest("/wharrgarbl");
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Unknown command"));
    game.debugConsoleRunCommandForTest("/undead spawn notarealundead");
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Unknown undead"));

    // /op thermal: makes the reveal silhouette permanent for every enemy.
    CHECK(!game.debugEnemyRevealVisibleForTest(spawned));
    game.debugConsoleRunCommandForTest("/op thermal");
    CHECK(game.debugOpThermalForTest());
    CHECK(game.debugEnemyRevealVisibleForTest(spawned));
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Thermal reveal overlay ON"));
    game.debugOpenConsoleForTest();
    game.render();   // overlay render path
    game.debugCloseConsoleForTest();
    game.debugConsoleRunCommandForTest("/op thermal off");
    CHECK(!game.debugOpThermalForTest());
    CHECK(!game.debugEnemyRevealVisibleForTest(spawned));
    game.debugConsoleRunCommandForTest("/op thermal on");
    CHECK(game.debugOpThermalForTest());
    CHECK(game.debugEnemyRevealVisibleForTest(spawned));

    // /op infinite ammo works even in paid Undead mode.
    game.debugSelectWeaponForTest(0);
    CHECK(!game.debugWeaponInfiniteForTest());
    game.debugConsoleRunCommandForTest("/op infinite ammo");
    CHECK(game.debugOpInfiniteAmmoForTest());
    CHECK(game.debugWeaponInfiniteForTest());
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Infinite ammo ON"));
    game.debugConsoleRunCommandForTest("/op infinite ammo off");
    CHECK(!game.debugOpInfiniteAmmoForTest());
    CHECK(!game.debugWeaponInfiniteForTest());

    // /op infinite health blocks damage and toggles off again.
    game.debugSetPlayerHealthForTest(100.0f);
    game.debugConsoleRunCommandForTest("/op infinite health");
    CHECK(game.debugOpInfiniteHealthForTest());
    game.debugDamagePlayerWithAmmoForTest(60.0f, 0);
    CHECK(std::fabs(game.debugPlayerHealth() - 100.0f) < 0.01f);
    game.debugConsoleRunCommandForTest("/op infinite health off");
    CHECK(!game.debugOpInfiniteHealthForTest());
    game.debugDamagePlayerWithAmmoForTest(30.0f, 0);
    CHECK(std::fabs(game.debugPlayerHealth() - 70.0f) < 0.01f);

    // /cash add / set, optional player token and clamping.
    const int cashBefore = game.debugMoneyForTest();
    game.debugConsoleRunCommandForTest("/cash add 500");
    CHECK(game.debugMoneyForTest() ==
          std::min(economy::kMaxMoney, cashBefore + 500));
    game.debugConsoleRunCommandForTest("/cash set 2500");
    CHECK(game.debugMoneyForTest() == 2500);
    game.debugConsoleRunCommandForTest("/cash add 125 player");
    CHECK(game.debugMoneyForTest() == 2625);
    game.debugConsoleRunCommandForTest("/cash set 999999");
    CHECK(game.debugMoneyForTest() == economy::kMaxMoney);
    game.debugConsoleRunCommandForTest("/cash set -50");
    CHECK(game.debugMoneyForTest() == 0);
    game.debugConsoleRunCommandForTest("/cash add notanumber");
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Invalid amount"));

    // /undead round jumps to the requested round and starts it.
    game.debugConsoleRunCommandForTest("/undead round 5");
    CHECK(game.debugUndeadWaveForTest() == 5);
    CHECK(game.debugUndeadWaveActiveForTest());
    CHECK(game.debugUndeadSpawnsRemainingForTest() > 0);
    CHECK(game.debugUndeadAliveForTest() == 0);

    // Plain text is echoed and reports that global chat is not implemented yet.
    game.debugConsoleSetInputForTest("hello everyone");
    game.debugConsoleSubmitForTest();
    CHECK(!game.debugConsoleOpenForTest());
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Global chat"));

    // /help lists commands.
    game.debugConsoleRunCommandForTest("/help");
    CHECK(contains(game.debugConsoleLastMessageForTest(), "/cash"));
    game.render();   // feedback overlay path must not crash

    // /undead spawn works in non-Undead modes too; /undead round stays mode-bound.
    if (!game.debugStartMapWithModeForTest("large.map", 0)) {
        std::printf("FAIL: could not start deathmatch map\n");
        return 1;
    }
    game.debugStepForTest(2, kDt);
    // Use a fixed, open spawn spot so the spawned-undead movement check does
    // not depend on which large.map spawn point was selected randomly.
    game.debugSetFeetForTest(glm::vec3(0.0f, 0.0f, -20.0f));
    game.debugSetYawForTest(0.0f);
    game.debugStepForTest(2, kDt);
    const int dmAliveBefore = game.debugUndeadAliveForTest();
    game.debugConsoleRunCommandForTest("/undead spawn brute");
    CHECK(game.debugUndeadAliveForTest() == dmAliveBefore + 1);
    const int dmBrute = game.debugLastSpawnedEnemyForTest();
    CHECK(dmBrute >= 0);
    CHECK(game.debugEnemyKindForTest(dmBrute) == (int)undead::BRUTE);
    CHECK(contains(game.debugConsoleLastMessageForTest(), "Spawned BRUTE"));
    const glm::vec3 bruteStart = game.debugEnemyPositionForTest(dmBrute);
    for (int i = 0; i < 30; ++i) game.debugStepForTest(1, kDt);
    CHECK(glm::length(game.debugEnemyPositionForTest(dmBrute) - bruteStart) > 0.05f);
    game.render();   // spawned undead must use the undead model path
    game.debugConsoleRunCommandForTest("/undead round 3");
    CHECK(contains(game.debugConsoleLastMessageForTest(), "require Undead mode"));

    std::printf(failures ? "CONSOLE TEST: %d FAILURES\n" : "CONSOLE TEST: ALL OK\n",
                failures);
    game.cleanup();
    return failures ? 1 : 0;
}
