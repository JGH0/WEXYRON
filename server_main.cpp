/**
 * @file server_main.cpp
 * @brief Standalone server executable for LAN multiplayer
 */

#include <iostream>
#include <signal.h>
#include <chrono>
#include <cstdlib>
#include <string>
#include <thread>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <map>
#include <set>
#include <cstring>
#include <cmath>
#include "../src/network/network.hpp"
#include "../src/network/server_config.hpp"
#include "../src/network/server_bomb.hpp"
#include "../src/network/server_bots.hpp"
#include "../src/game/economy.hpp"
#include "../src/game/ammo.hpp"
#include "../src/game/roles.hpp"
#include "../src/game/weapon_defs.hpp"

NetworkServer* g_server = nullptr;

// Helper function to get environment variable with default
std::string getEnv(const std::string& key, const std::string& defaultValue = "") {
    const char* value = std::getenv(key.c_str());
    return value ? value : defaultValue;
}

// Helper function to get environment variable as int
int getEnvInt(const std::string& key, int defaultValue) {
    const char* value = std::getenv(key.c_str());
    return value ? std::atoi(value) : defaultValue;
}

// Helper function to get environment variable as float
float getEnvFloat(const std::string& key, float defaultValue) {
    const char* value = std::getenv(key.c_str());
    return value ? std::atof(value) : defaultValue;
}

// Helper function to get environment variable as bool
bool getEnvBool(const std::string& key, bool defaultValue) {
    const char* value = std::getenv(key.c_str());
    if (!value) return defaultValue;
    std::string val(value);
    std::transform(val.begin(), val.end(), val.begin(), ::tolower);
    return val == "true" || val == "1" || val == "yes";
}

// setting(): resolve one value with the documented precedence:
//   1. command-line argument (handled by the caller, overrides the result)
//   2. environment variable (docker-compose / .env)
//   3. server_config.json
//   4. built-in default
// `jsonSection`/`jsonKey` are empty when the setting has no JSON entry.
struct SettingSource {
    std::string origin;   // "env", "server_config.json" or "default"
    bool fromEnv = false;
};

std::string settingString(const ServerConfig& cfg, const std::string& envKey,
                          const std::string& section, const std::string& key,
                          const std::string& fallback, SettingSource* src = nullptr) {
    if (!envKey.empty()) {
        const char* value = std::getenv(envKey.c_str());
        if (value) {
            if (src) { src->origin = "env " + envKey; src->fromEnv = true; }
            return value;
        }
    }
    const std::string jsonKey = section.empty() ? std::string() : section + "." + key;
    if (!jsonKey.empty() && cfg.has(jsonKey)) {
        if (src) src->origin = cfg.path();
        return cfg.getString(jsonKey, fallback);
    }
    if (src) src->origin = "default";
    return fallback;
}

int settingInt(const ServerConfig& cfg, const std::string& envKey,
               const std::string& section, const std::string& key,
               int fallback, SettingSource* src = nullptr) {
    if (!envKey.empty()) {
        const char* value = std::getenv(envKey.c_str());
        if (value) {
            if (src) { src->origin = "env " + envKey; src->fromEnv = true; }
            return std::atoi(value);
        }
    }
    const std::string jsonKey = section.empty() ? std::string() : section + "." + key;
    if (!jsonKey.empty() && cfg.has(jsonKey)) {
        if (src) src->origin = cfg.path();
        return cfg.getInt(jsonKey, fallback);
    }
    if (src) src->origin = "default";
    return fallback;
}

float settingFloat(const ServerConfig& cfg, const std::string& envKey,
                   const std::string& section, const std::string& key,
                   float fallback, SettingSource* src = nullptr) {
    if (!envKey.empty()) {
        const char* value = std::getenv(envKey.c_str());
        if (value) {
            if (src) { src->origin = "env " + envKey; src->fromEnv = true; }
            return static_cast<float>(std::atof(value));
        }
    }
    const std::string jsonKey = section.empty() ? std::string() : section + "." + key;
    if (!jsonKey.empty() && cfg.has(jsonKey)) {
        if (src) src->origin = cfg.path();
        return static_cast<float>(cfg.getDouble(jsonKey, fallback));
    }
    if (src) src->origin = "default";
    return fallback;
}

/// "unlimited" for -1, otherwise "N player(s)".
std::string perMachineText(int limit) {
    if (limit < 0) return "unlimited";
    return std::to_string(limit) + " player(s)";
}

void signalHandler(int sig) {
    std::cout << "\nShutting down server..." << std::endl;
    if (g_server) {
        g_server->stop();
    }
    exit(0);
}

int main(int argc, char* argv[]) {
    // server_config.json next to the server binary (or in the working dir).
    ServerConfig config;
    const char* configPath = std::getenv("SERVER_CONFIG");
    const std::string configFile = configPath ? configPath : "server_config.json";
    const bool configLoaded = config.load(configFile);

    // Settings: CLI args take precedence over environment variables, which
    // take precedence over server_config.json, which takes precedence over
    // the built-in defaults (see SettingSource above).
    SettingSource srcPort, srcMax, srcPerMachine, srcBots, srcBotAccuracy;

    uint16_t port = static_cast<uint16_t>(settingInt(config, "SERVER_PORT", "server", "port", 7777, &srcPort));
    std::string serverName = settingString(config, "SERVER_NAME", "server", "name", "WEXYRON Server");
    int maxPlayers = settingInt(config, "MAX_PLAYERS", "server", "maxPlayers", 16, &srcMax);
    // Players allowed from one machine (same PC/IP + machine id).
    //   -1 = unlimited, 0 = nobody, N = up to N instances per PC.
    int maxPlayersPerMachine = settingInt(config, "MAX_PLAYERS_PER_MACHINE", "server",
                                          "maxPlayersPerMachine", -1, &srcPerMachine);
    std::string region = settingString(config, "", "server", "region", "US-East");
    std::string description = settingString(config, "", "server", "description", "Custom game server");
    float timeout = settingFloat(config, "TIMEOUT", "network", "timeout", 10.0f);
    // Round time to plant the bomb (defenders win when it expires unplanted).
    float roundTime = settingFloat(config, "ROUND_TIME", "gameplay", "roundTime", 115.0f);
    // Round-start freeze: no movement/buying for this long, then 20 s of
    // buy grace while the player has not moved.
    float freezeTime = settingFloat(config, "FREEZE_TIME", "gameplay", "freezeTime", 10.0f);
    if (freezeTime < 0.0f) freezeTime = 0.0f;
    if (freezeTime > 60.0f) freezeTime = 60.0f;

    // Bots (server-controlled players).
    int botCount = settingInt(config, "BOTS_COUNT", "bots", "count", 0, &srcBots);
    float botAccuracy = settingFloat(config, "BOTS_ACCURACY", "bots", "accuracy", 0.65f, &srcBotAccuracy);
    std::string defaultMap = settingString(config, "DEFAULT_MAP", "gameplay", "defaultMap", "simple.map");
    const bool friendlyFire = getEnvBool("FRIENDLY_FIRE",
                                          config.getBool("gameplay.friendlyFire", false));

    // Override with command line arguments if provided (highest precedence)
    if (argc > 1) {
        port = static_cast<uint16_t>(std::atoi(argv[1]));
        srcPort.origin = "command line";
    }
    if (argc > 2) {
        serverName = argv[2];
    }
    if (argc > 3) {
        maxPlayersPerMachine = std::atoi(argv[3]);
        srcPerMachine.origin = "command line";
    }
    if (argc > 4) {
        botCount = std::atoi(argv[4]);
        srcBots.origin = "command line";
    }
    if (argc > 5) {
        botAccuracy = static_cast<float>(std::atof(argv[5]));
        srcBotAccuracy.origin = "command line";
    }

    if (maxPlayers < 1) maxPlayers = 1;
    if (maxPlayersPerMachine < -1) maxPlayersPerMachine = -1;
    if (botCount < 0) botCount = 0;
    if (botCount > ServerBotManager::kMaxBots) botCount = ServerBotManager::kMaxBots;
    if (botCount > maxPlayers) botCount = maxPlayers;
    if (botAccuracy < 0.0f) botAccuracy = 0.0f;
    if (botAccuracy > 1.0f) botAccuracy = 1.0f;

    std::cout << "========================================" << std::endl;
    std::cout << "  " << serverName << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Port: " << port << "   (" << srcPort.origin << ")" << std::endl;
    std::cout << "Max Players: " << maxPlayers << "   (" << srcMax.origin << ")" << std::endl;
    std::cout << "Max Players Per Machine: " << perMachineText(maxPlayersPerMachine)
              << "   (" << srcPerMachine.origin << ")" << std::endl;
    std::cout << "Bots: " << botCount << "   (" << srcBots.origin << ")" << std::endl;
    std::cout << "Bot Accuracy: " << botAccuracy << "   (" << srcBotAccuracy.origin << ")" << std::endl;
    std::cout << "Bots World: " << defaultMap << std::endl;
    std::cout << "Round Time: " << roundTime << "s" << std::endl;
    std::cout << "Freeze Time: " << freezeTime << "s" << std::endl;
    std::cout << "Region: " << region << std::endl;
    std::cout << "Description: " << description << std::endl;
    if (configLoaded) {
        std::cout << "Config: " << config.path() << " (" << config.size() << " keys)" << std::endl;
    } else {
        std::cout << "Config: " << configFile
                  << " not found or invalid - using environment/defaults" << std::endl;
    }
    std::cout << "Press Ctrl+C to stop" << std::endl;
    std::cout << "========================================" << std::endl;

    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    NetworkServer server;
    ServerBombManager bombManager;   // authoritative bomb state (per map)
    ServerBotManager botManager;     // server-controlled players (pool)
    g_server = &server;

    // A new bomb round revives every human on that map. Their clients learn
    // the new round from the BombState broadcast and reset locally; keeping
    // this state-only avoids a second "alive" packet racing that reset (which
    // looked like being respawned twice).
    auto reviveHumansOnMap = [&server](const std::string& mapName) {
        for (ServerPlayer* player : server.getPlayers()) {
            if (!player->active || player->isBot) continue;
            if (mapName != std::string(player->mapName)) continue;
            player->isDead = false;
            player->health = 100.0f;
            player->velocity = glm::vec3(0.0f);
            player->spawnProtection = 1.0f;
        }
    };
    server.setServerName(serverName);
    server.setMaxPlayers(maxPlayers);
    server.setMaxPlayersPerMachine(maxPlayersPerMachine);
    if (timeout > 0.0f) server.setTimeoutSeconds(timeout);

    // ── Pre-match lobbies ────────────────────────────────────────────────────
    // A lobby is the match setup for one map: the humans in it, their teams,
    // their ready flags and the bot allocation. Every client receives the
    // state of every open lobby, so map selection can list joinable setups.
    auto collectLobbies = [&server]() {
        std::map<std::string, std::vector<ServerPlayer*>> byMap;
        for (ServerPlayer* player : server.getPlayers()) {
            if (player->isBot || !player->inLobby) continue;
            const std::string map = player->lobbyMapName[0] != '\0'
                                        ? std::string(player->lobbyMapName)
                                        : std::string(player->mapName);
            byMap[map].push_back(player);
        }
        return byMap;
    };

    std::set<std::string> knownLobbyMaps;
    auto broadcastLobbyStates = [&server, &botManager, botAccuracy, &knownLobbyMaps,
                                 &collectLobbies]() {
        const auto byMap = collectLobbies();
        std::set<std::string> mapsToSend;
        for (const auto& entry : byMap) mapsToSend.insert(entry.first);
        // Also clear a lobby that just became empty on every client.
        for (const std::string& map : knownLobbyMaps) mapsToSend.insert(map);

        for (const std::string& map : mapsToSend) {
            LobbyStatePacket state{};
            state.header.magic = PACKET_MAGIC;
            state.header.type = PACKET_LOBBY_STATE;
            state.header.sequence = 0;
            state.header.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
            state.header.clientId = 0;
            std::strncpy(state.mapName, map.c_str(), sizeof(state.mapName) - 1);
            state.mapName[sizeof(state.mapName) - 1] = '\0';
            state.botPool = static_cast<uint8_t>(botManager.poolSize());
            state.botsTeamA = static_cast<uint8_t>(botManager.assignedTeamA());
            state.botsTeamB = static_cast<uint8_t>(botManager.assignedTeamB());
            state.botAccuracy = static_cast<uint8_t>(std::lround(botManager.currentAccuracy() * 100.0f));
            state.botMaxAccuracy = static_cast<uint8_t>(std::lround(botAccuracy * 100.0f));

            auto it = byMap.find(map);
            if (it != byMap.end()) {
                std::vector<ServerPlayer*> members = it->second;
                std::sort(members.begin(), members.end(),
                          [](const ServerPlayer* a, const ServerPlayer* b) {
                              if ((a->team & 1u) != (b->team & 1u)) return (a->team & 1u) < (b->team & 1u);
                              return a->id < b->id;
                          });
                state.gameMode = members.front()->lobbyGameMode;
                state.matchFormat = members.front()->lobbyMatchFormat;
                state.playerCount = static_cast<uint8_t>(
                    std::min(members.size(), MAX_LOBBY_PLAYERS));
                for (size_t i = 0; i < members.size() && i < MAX_LOBBY_PLAYERS; ++i) {
                    LobbyPlayerEntry& entry = state.players[i];
                    entry.id = members[i]->id;
                    entry.team = static_cast<uint8_t>(members[i]->team & 1u);
                    entry.ready = members[i]->lobbyReady ? 1 : 0;
                    std::strncpy(entry.name, members[i]->playerName,
                                 sizeof(entry.name) - 1);
                    entry.name[sizeof(entry.name) - 1] = '\0';
                    if (entry.ready) ++state.readyCount;
                }
            }
            server.broadcastPacket(&state, sizeof(state));
        }

        knownLobbyMaps.clear();
        for (const auto& entry : byMap) knownLobbyMaps.insert(entry.first);
    };

    // Once every member of a map lobby pressed READY, tell those clients to
    // start. The packet is repeated until they leave the lobby, so a lost UDP
    // datagram cannot strand a ready lobby forever.
    std::map<std::string, std::chrono::steady_clock::time_point> lastLobbyStart;
    auto startReadyLobbies = [&server, &botManager, &collectLobbies, &lastLobbyStart]() {
        const auto byMap = collectLobbies();
        const auto now = std::chrono::steady_clock::now();

        for (const auto& entry : byMap) {
            const std::string& map = entry.first;
            const std::vector<ServerPlayer*>& members = entry.second;
            if (members.empty()) continue;

            bool allReady = true;
            for (const ServerPlayer* player : members) {
                if (!player->lobbyReady) { allReady = false; break; }
            }
            if (!allReady) {
                lastLobbyStart.erase(map);
                continue;
            }

            auto last = lastLobbyStart.find(map);
            if (last != lastLobbyStart.end() &&
                now - last->second < std::chrono::milliseconds(750)) {
                continue;
            }
            lastLobbyStart[map] = now;

            LobbyStartPacket start{};
            start.header.magic = PACKET_MAGIC;
            start.header.type = PACKET_LOBBY_START;
            start.header.sequence = 0;
            start.header.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                now.time_since_epoch()).count();
            start.header.clientId = 0;
            std::strncpy(start.mapName, map.c_str(), sizeof(start.mapName) - 1);
            start.mapName[sizeof(start.mapName) - 1] = '\0';
            start.gameMode = members.front()->lobbyGameMode;
            start.matchFormat = members.front()->lobbyMatchFormat;
            start.botsTeamA = static_cast<uint8_t>(botManager.assignedTeamA());
            start.botsTeamB = static_cast<uint8_t>(botManager.assignedTeamB());
            start.botAccuracy = static_cast<uint8_t>(
                std::lround(botManager.currentAccuracy() * 100.0f));
            start.playerCount = static_cast<uint8_t>(
                std::min(members.size(), MAX_LOBBY_PLAYERS));
            for (size_t i = 0; i < members.size() && i < MAX_LOBBY_PLAYERS; ++i) {
                start.players[i].id = members[i]->id;
                start.players[i].team = static_cast<uint8_t>(members[i]->team & 1u);
            }
            for (const ServerPlayer* player : members) {
                server.sendToPlayer(player->id, &start, sizeof(start));
            }
            std::cout << "[Lobby] Starting " << map << " with " << members.size()
                      << " player(s)" << std::endl;
        }

        // Forget throttles for lobbies that closed.
        for (auto it = lastLobbyStart.begin(); it != lastLobbyStart.end();) {
            if (byMap.find(it->first) == byMap.end()) it = lastLobbyStart.erase(it);
            else ++it;
        }
    };

    // Set up callbacks
    // The authoritative economy sender is installed after the bomb manager
    // exists (it needs the round age for the buy phase); this indirection also
    // lets the input handler sync a player who joins a running round.
    std::function<void(ServerPlayer*)> sendEconomy;

    // The server has no map geometry, so it never invents spawn positions:
    // the client (which knows the map) spawns, and its first input tells the
    // server where that is.
    server.onPlayerConnect = [&server, &broadcastLobbyStates](uint32_t id) {
        if (ServerPlayer* player = server.getPlayer(id)) {
            player->spawnProtection = 1.0f;
            for (ServerPlayer* other : server.getPlayers()) {
                if (other->id != id) {
                    player->position = other->position;
                    break;
                }
            }
        }
        broadcastLobbyStates();
        std::cout << "[Server] Player " << id << " connected (" << server.getCurrentPlayerCount() << "/" << server.getMaxPlayers() << ")" << std::endl;
    };

    server.onPlayerDisconnect = [&server, &bombManager, &broadcastLobbyStates](uint32_t id) {
        bombManager.onPlayerDisconnected(id);
        // The callback runs before the player record is erased; hide it from
        // the lobby roster we are about to broadcast.
        if (ServerPlayer* player = server.getPlayer(id)) player->inLobby = false;
        broadcastLobbyStates();
        std::cout << "[Server] " << (server.isBot(id) ? "Bot " : "Player ")
                  << id << " disconnected (" << server.getCurrentPlayerCount() << "/"
                  << server.getMaxPlayers() << ")" << std::endl;
    };
    
    server.onPlayerInput = [&server, &bombManager, &sendEconomy](uint32_t id, const PlayerInputPacket& input) {
        // Process player input on server (authoritative)
        ServerPlayer* player = server.getPlayer(id);
        if (!player) return;

        // Remember the mode the client is in: bomb defusal keeps a dead
        // player in spectator mode until that client starts the next round.
        player->gameMode = input.gameMode;
        player->matchFormat = input.matchFormat;
        player->stance = input.stance <= 2 ? input.stance : 0;
        player->weaponId = input.weaponId < weapon_defs::kWeaponCount ? input.weaponId : 0;
        player->pilotingDrone = input.pilotingDrone != 0;

        // A client that joins a running bomb round did not see the round-start
        // reset; send the authoritative starting economy once so it drops the
        // locally guessed round-1 grenades.
        if (player->gameMode == 2 && !player->economyInitialised) {
            player->economyInitialised = true;
            player->buyWindowClosed = false;
            if (sendEconomy) sendEconomy(player);
        }

        // Moving after the round-start freeze ends the buy window for the
        // rest of the round (the client applies the same rule; this enforces
        // it on the authoritative side).
        if (player->gameMode == 2) {
            const ServerBombManager::Snapshot bomb = bombManager.snapshot(player->mapName);
            const bool afterFreeze = bomb.valid && bomb.roundActive &&
                                     bomb.roundAge >= bomb.freezeTime;
            const bool moved = std::abs(input.moveX) + std::abs(input.moveZ) > 0.01f ||
                               input.jump;
            if (afterFreeze && moved) player->buyWindowClosed = true;
        }

        // The server owns the economic loadout: reject a held weapon the
        // player has not bought (the client normally prevents this already).
        if (player->gameMode == 2) {
            const uint8_t w = player->weaponId;
            const bool invalid =
                (w == 1 && player->primary != 1) ||
                (w == 2 && player->primary != 2) ||
                (w == 3 && !player->hasHEGrenade) ||
                (w == 4 && !player->hasFlashbang) ||
                (w == 6 && player->melee != economy::MELEE_AXE) ||
                (w == 7 && player->melee != economy::MELEE_MACE) ||
                (w == 8 && player->melee != economy::MELEE_LUNGE) ||
                (w == 15 && player->melee != economy::MELEE_SHIELD) ||
                (w == 5 && player->melee != economy::MELEE_KNIFE) ||
                (w == 9 && player->sidearm != 1) ||
                (w == 10 && player->primary != 3) ||
                (w == 11 && player->primary != 4) ||
                (w == 12 && !player->hasAPMine) ||
                (w == 13 && !player->hasSmokeGrenade) ||
                (w == 16 && player->primary != 6);
            if (invalid) player->weaponId = 0;
        }

        // The client is on a menu page over a running match. Keep its player
        // record (and its body on the map) exactly as it is: no movement, no
        // death adoption, and the respawn loop below holds any respawn until
        // the client is back in the round.
        const bool returnedFromMenu = player->inMenu && input.inMenu == 0;
        player->inMenu = input.inMenu != 0;
        if (player->inMenu) return;
        // The client may have died while browsing (and respawned locally just
        // now, possibly after the server already brought it back). A short
        // protection on the way out prevents an instant death on return.
        if (returnedFromMenu) {
            player->spawnProtection = std::max(player->spawnProtection, 1.0f);
        }

        // A client that reports itself dead/spectating does not move its body.
        // If the server did not know yet (a lost damage packet, a fall, a
        // local death), adopt the client's death state so every other client
        // hides the body immediately. The respawn/round logic then brings it
        // back through the normal path.
        if (!input.alive) {
            if (!player->isDead) {
                // Right after a respawn the client may still be sending the
                // death from its previous life (the respawn state is on its
                // way). Adopting that made the player die again in a loop.
                // Keep it alive and resend the respawned state so the client
                // can catch up.
                if (player->spawnProtection > 0.0f) {
                    // Bomb clients reset from the new-round BombState, so
                    // they must not also receive an alive state (that raced
                    // the reset and respawned them twice).
                    if (player->gameMode != 2) {
                        server.broadcastPlayerStateToMap(
                            player->id, player->mapName, player->position, player->velocity,
                            player->yaw, player->pitch, player->health, player->isDead, true);
                    }
                    return;
                }
                player->isDead = true;
                player->health = 0.0f;
                player->velocity = glm::vec3(0.0f);
                server.broadcastPlayerStateToMap(
                    player->id, player->mapName, player->position, player->velocity,
                    player->yaw, player->pitch, player->health, player->isDead, true);
            }
            return;
        }

        // The client came back to life. In a round-based mode a dead player
        // only comes back when the next round starts: a stale alive input in
        // the middle of a round (or after its result) must not respawn them.
        // The server revives the players itself when it starts the next round,
        // and the repeated BombState broadcast carries that reset to clients.
        if (player->isDead && player->gameMode == 2) {
            const ServerBombManager::Snapshot bomb = bombManager.snapshot(player->mapName);
            if (bomb.valid && (bomb.roundEnded || bomb.roundActive)) {
                player->velocity = glm::vec3(0.0f);
                // Self-heal a client that still thinks it is alive: send the
                // authoritative death so it enters spectator instead of
                // walking around with a body everyone else sees frozen.
                server.broadcastPlayerStateToMap(
                    player->id, player->mapName, player->position, player->velocity,
                    player->yaw, player->pitch, 0.0f, true, true);
                return;
            }
        }

        // Make the server match, then let it move again from the next input.
        // A fresh respawn grants one second of spawn protection.
        if (player->isDead) {
            player->isDead = false;
            player->health = 100.0f;
            player->velocity = glm::vec3(0.0f);
            player->spawnProtection = 1.0f;
            server.broadcastPlayerStateToMap(
                player->id, player->mapName, player->position, player->velocity,
                player->yaw, player->pitch, player->health, player->isDead, true);
        }
        
        // Update player state based on input
        // Use client position from input packet (client-authoritative movement).
        // The client reports its position AT EYE LEVEL (camera height); the
        // server keeps feet positions (spawns and broadcasts use them), or it
        // would spawn projectiles above every victim's head. The eye offset
        // follows the stance, so a crouching / prone player's feet stay on the
        // floor and the remote hit box starts at the right height.
        const float eyeHeight = input.stance == 1 ? 1.05f
                              : input.stance == 2 ? 0.35f
                                                  : 1.6f;
        float feetY = input.posY - eyeHeight;
        // Stay inside the playable volume (a stray packet must not send a
        // player under the map, where it can never be hit again).
        feetY = std::min(18.0f, std::max(-10.0f, feetY));
        player->position.x = std::min(500.0f, std::max(-500.0f, input.posX));
        player->position.y = feetY;
        player->position.z = std::min(500.0f, std::max(-500.0f, input.posZ));
        player->yaw = input.yaw;
        player->pitch = input.pitch;
        
        // Keep velocity for potential server-side physics
        float moveSpeed = 5.0f;
        player->velocity.x = input.moveX * moveSpeed;
        player->velocity.z = input.moveZ * moveSpeed;
        
        // Handle jump
        if (input.jump && player->position.y <= 2.0f) {
            player->velocity.y = 4.0f;
        }
        
        // Apply gravity
        player->velocity.y -= 9.8f * 0.016f;
        
        // Ground collision (feet on the floor)
        if (player->position.y < 0.0f) {
            player->position.y = 0.0f;
            player->velocity.y = 0.0f;
        }
        
        // Projectiles are not invented here. The client that fired reports the
        // exact ProjectileSpawnPacket (type, speed, pellet count), and the
        // server relays it; deriving shots from input.weaponId mixed up weapon
        // ids and projectile types (a shotgun pellet showed up as a grenade).
        
        // Broadcast updated state only to clients on the same map
        server.broadcastPlayerStateToMap(
            id,
            player->mapName,
            player->position,
            player->velocity,
            player->yaw,
            player->pitch,
            player->health,
            player->isDead
        );
    };
    
    if (!server.start(port)) {
        std::cerr << "Failed to start server!" << std::endl;
        return 1;
    }

    // Team deathmatch scoreboard (kill counters), per map. The server is the
    // only place where all players' and bots' kills meet, so clients use this
    // broadcast instead of their local view of the score.
    std::map<std::string, std::pair<int, int>> teamKills;
    auto broadcastMatchState = [&server](const std::string& mapName, int a, int b) {
        MatchStatePacket state{};
        state.header.magic = PACKET_MAGIC;
        state.header.type = PACKET_MATCH_STATE;
        state.header.sequence = 0;
        state.header.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        state.header.clientId = 0;
        state.gameMode = 1;
        state.teamAScore = static_cast<uint8_t>(std::max(0, std::min(255, a)));
        state.teamBScore = static_cast<uint8_t>(std::max(0, std::min(255, b)));
        server.broadcastToMap(mapName, &state, sizeof(state), 0);
    };

    // ── Damage ───────────────────────────────────────────────────────────────
    // Hits from clients are resolved by the shooter against the victim's body
    // box, so they arrive already validated. Bot damage (bullets resolved by
    // the AI, grenade blasts resolved server-side) goes through the same
    // function, so death/broadcast behaviour is identical for both.
    //
    // Damage is clamped so a bad packet cannot deal more than a hit is worth;
    // grenade / flashbang blasts stay lethal but are not stacked.
    auto applyDamage = [&server, &teamKills, &broadcastMatchState, &sendEconomy](
                                 uint32_t shooterId, uint32_t victimId,
                                 float damage, uint8_t weaponId,
                                 ammo::Type ammoType = ammo::FMJ) {
        ServerPlayer* victim = server.getPlayer(victimId);
        if (!victim || victim->isDead) return;
        // Spawn protection: ignore every hit during the first second of a life.
        if (victim->spawnProtection > 0.0f) return;

        // A sniper body shot (100) is lethal; its headshot (200) is capped at
        // 160. Grenade blasts stay lethal but are not stacked. Weapon ids 5-8
        // are melee weapons, whose heavy hits are meant to be lethal.
        if (weaponId == 4) {
            damage = std::min(damage, 160.0f);
        } else if (weaponId >= 5 && weaponId <= 8) {
            damage = std::min(damage, 110.0f);
        } else if (weaponId >= 1 && weaponId != 9) {
            damage = std::min(damage, 75.0f);
        } else {
            damage = std::min(damage, 100.0f);
        }
        if (damage <= 0.0f) return;

        // Kevlar absorbs part of each hit and is worn down by the absorbed
        // amount. It works in every mode (the free buy menu can grant it).
        // The ammo type decides how much of the hit body armour stops: AP
        // punches through, JHP is stopped by most of it.
        if (victim->armor > 0) {
            const float absorbed = std::min(damage * ammo::armorAbsorb(ammoType),
                                            static_cast<float>(victim->armor));
            damage -= absorbed;
            victim->armor = static_cast<uint8_t>(
                std::max(0, victim->armor - static_cast<int>(std::ceil(absorbed))));
        }
        if (damage <= 0.0f) return;

        victim->health -= damage;
        victim->velocity = glm::vec3(0.0f);
        if (victim->health < 0.0f) victim->health = 0.0f;
        if (victim->health <= 0.0f) victim->isDead = true;
        if (victim->isDead && victim->gameMode == 2) {
            // CS-style round loss: dying loses the bought loadout (money and
            // the loss bonus persist). A survivor keeps the gear.
            victim->diedThisRound = true;
        } else if (victim->isDead) {
            // Free modes are per-life: a respawn starts with fresh armor.
            victim->armor = 0;
            victim->defuseKit = false;
        }

        ServerPlayer* shooter = server.getPlayer(shooterId);

        // Face the shooter: the victim's camera yaw follows `yaw` on its
        // client, so this is the "you were hit from there" turn.
        if (shooter) {
            const float dx = shooter->position.x - victim->position.x;
            const float dz = shooter->position.z - victim->position.z;
            if (dx * dx + dz * dz > 0.0001f) {
                victim->yaw = glm::degrees(std::atan2(dz, dx));
            }
        }

        // Team deathmatch kill score. Only enemy teams score; friendly fire
        // and self/blast deaths (shooterId 0) do not change the board.
        if (victim->isDead && victim->gameMode == 1 && shooter &&
            shooter->id != victim->id && shooter->team != victim->team) {
            auto& score = teamKills[std::string(victim->mapName)];
            if (shooter->team == 0) ++score.first;
            else                    ++score.second;
            broadcastMatchState(victim->mapName, score.first, score.second);
        }

        // Economic kill reward: every kill of an enemy in bomb defusal pays
        // the shooter. Bots do not have money, so only humans are updated.
        if (victim->isDead && victim->gameMode == 2 && shooter &&
            !shooter->isBot && shooter->id != victim->id &&
            shooter->team != victim->team) {
            shooter->money = static_cast<uint16_t>(std::min<int>(
                economy::kMaxMoney, shooter->money + economy::kKillReward));
            if (sendEconomy) sendEconomy(shooter);
        }
        // Armor was consumed (any mode): keep the victim's HUD in sync.
        if (!victim->isBot && sendEconomy) {
            sendEconomy(victim);
        }

        std::cout << "[Server] " << (victim->isBot ? "Bot " : "Player ")
                  << victim->id << " hit by " << (server.isBot(shooterId) ? "bot " : "player ")
                  << shooterId << " for " << damage
                  << " (health " << victim->health << ")"
                  << (victim->isDead ? " - DEAD" : "") << std::endl;

        server.broadcastPlayerStateToMap(
            victim->id, victim->mapName, victim->position, victim->velocity,
            victim->yaw, victim->pitch, victim->health, victim->isDead, true);
    };

    server.onPlayerDamage = [applyDamage](uint32_t shooterId, const PlayerDamagePacket& hit) {
        applyDamage(shooterId, hit.header.clientId, static_cast<float>(hit.damage),
                    hit.weaponId, static_cast<ammo::Type>(hit.ammoType));
    };

    // ── Server-authoritative bomb ────────────────────────────────────────────
    // The client only asks to plant/defuse; the server validates and advances
    // the bomb, then broadcasts its state to every player on the map. This
    // also makes the bomb visible to other clients and usable by bots.
    ServerBombManager::Config bombConfig;
    bombConfig.mapDirectory = "assets/maps";
    bombConfig.roundTime = roundTime;
    bombConfig.freezeTime = freezeTime;
    bombManager.init(server, bombConfig);
    bombManager.onDamage = [applyDamage](uint32_t shooterId, uint32_t victimId,
                                         uint16_t damage, uint8_t weaponId) {
        applyDamage(shooterId, victimId, static_cast<float>(damage), weaponId);
    };

    // ── Server-authoritative economy ─────────────────────────────────────────
    // The buy menu only sends an intent. Money, the buy window, duplicate
    // checks and the resulting loadout all live here; clients receive the
    // authoritative balance/loadout in PACKET_ECONOMY_STATE.
    auto buyPhaseOpen = [&bombManager](const ServerPlayer& player) {
        if (player.gameMode != 2) return true;   // free modes have no window
        if (player.buyWindowClosed) return false;
        const ServerBombManager::Snapshot bomb = bombManager.snapshot(player.mapName);
        return bomb.valid && bomb.roundActive && !bomb.roundEnded &&
               bomb.roundAge <= bomb.freezeTime + economy::kBuyGraceSeconds;
    };

    sendEconomy = [&server, &bombManager, &buyPhaseOpen](ServerPlayer* player) {
        if (!player || player->isBot) return;
        EconomyStatePacket state{};
        state.header.magic = PACKET_MAGIC;
        state.header.type = PACKET_ECONOMY_STATE;
        state.header.sequence = 0;
        state.header.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
        state.header.clientId = 0;
        state.money = player->money;
        state.armor = player->armor;
        state.defuseKit = player->defuseKit ? 1 : 0;
        state.primary = player->primary;
        state.grenades = static_cast<uint8_t>((player->hasHEGrenade ? 1 : 0) |
                                              (player->hasFlashbang ? 2 : 0) |
                                              (player->hasAPMine ? 4 : 0) |
                                              (player->hasSmokeGrenade ? 8 : 0));
        state.melee = player->melee;
        state.sidearm = player->sidearm;
        for (int i = 0; i < weapon_defs::kWeaponCount; ++i) {
            state.ammo[i] = player->ammo[i];
            state.upgrades[i] = player->upgrades[i];
        }
        state.roleItems = player->roleItems;
        state.economic = player->gameMode == 2 ? 1 : 0;
        state.buyAllowed = buyPhaseOpen(*player) ? 1 : 0;
        server.sendToPlayer(player->id, &state, sizeof(state));
    };

    // Every round starts with pistol + knife. The first round of a fresh match
    // also hands out the two grenades; later rounds must buy them again.
    auto resetHumanEconomyOnMap = [&server, &sendEconomy](const std::string& mapName,
                                                         bool freshMatch) {
        for (ServerPlayer* player : server.getPlayers()) {
            if (!player->active || player->isBot) continue;
            if (mapName != std::string(player->mapName)) continue;
            // Called only from bomb-defusal round transitions; make sure the
            // server knows the mode even when the round-start packet arrived
            // before the client's first input.
            player->gameMode = 2;
            if (freshMatch || !player->economyInitialised) {
                player->money = economy::kStartingMoney;
                player->lossStreak = 0;
                player->economyInitialised = true;
                player->primary = 0;
                player->sidearm = 0;
                player->armor = 0;
                player->defuseKit = false;
                player->hasHEGrenade = freshMatch;
                player->hasFlashbang = freshMatch;
                player->hasAPMine = false;
                player->hasSmokeGrenade = false;
                player->hePieces = freshMatch ? economy::kMaxGrenadePieces : 0;
                player->flashbangPieces = freshMatch ? economy::kMaxGrenadePieces : 0;
                player->apMinePieces = 0;
                player->smokePieces = 0;
                // The melee slot starts as the default knife.
                player->melee = economy::MELEE_KNIFE;
                for (int i = 0; i < weapon_defs::kWeaponCount; ++i) {
                    player->ammo[i] = static_cast<uint8_t>(
                        weapon_defs::defaultAmmoForWeapon(i));
                }
                for (uint16_t& mask : player->upgrades) mask = 0;
                player->roleItems = 0;
            } else if (player->diedThisRound) {
                // Died last round: next round starts with only the pistol and
                // knife. Money and the loss bonus persist.
                player->primary = 0;
                player->sidearm = 0;
                player->armor = 0;
                player->defuseKit = false;
                player->hasHEGrenade = false;
                player->hasFlashbang = false;
                player->hasAPMine = false;
                player->hasSmokeGrenade = false;
                player->hePieces = 0;
                player->flashbangPieces = 0;
                player->apMinePieces = 0;
                player->smokePieces = 0;
                player->melee = economy::MELEE_KNIFE;
                for (int i = 0; i < weapon_defs::kWeaponCount; ++i) {
                    player->ammo[i] = static_cast<uint8_t>(
                        weapon_defs::defaultAmmoForWeapon(i));
                }
                for (uint16_t& mask : player->upgrades) mask = 0;
                player->roleItems = 0;
            }
            // A survivor keeps the current loadout (primary, grenades, armor,
            // kit); only the next round consumes the death flag.
            player->diedThisRound = false;
            player->buyWindowClosed = false;
            if (sendEconomy) sendEconomy(player);
        }
    };

    // Round payouts. A win pays the round bonus; a loss pays an escalating
    // loss bonus so a losing side can still buy the next round.
    bombManager.onRoundFinished = [&server, &sendEconomy](const std::string& mapName,
                                                          int winner) {
        for (ServerPlayer* player : server.getPlayers()) {
            if (!player->active || player->isBot) continue;
            if (mapName != std::string(player->mapName)) continue;
            if (player->gameMode != 2) continue;
            if (winner == (player->team & 1)) {
                player->money = static_cast<uint16_t>(std::min<int>(
                    economy::kMaxMoney, player->money + economy::kRoundWinReward));
                player->lossStreak = 0;
            } else if (winner == 0 || winner == 1) {
                player->lossStreak = std::min(economy::kLossBonusMaxStreak,
                                              player->lossStreak + 1);
                player->money = static_cast<uint16_t>(std::min<int>(
                    economy::kMaxMoney,
                    player->money + economy::lossBonus(player->lossStreak)));
            } else {
                continue;   // draw: no payout
            }
            if (sendEconomy) sendEconomy(player);
        }
    };

    server.onBuyAction = [&server, &buyPhaseOpen, &sendEconomy](
                                 uint32_t playerId, const BuyActionPacket& request) {
        ServerPlayer* player = server.getPlayer(playerId);
        if (!player || !player->active) return;
        const bool economic = player->gameMode == 2;
        if (economic) {
            if (player->isDead) return;
            if (!buyPhaseOpen(*player)) return;
        }

        const bool isSell = (request.item & 0x80u) != 0;
        const bool isUpgrade = !isSell && (request.item & 0x40u) != 0;
        const economy::Item item =
            static_cast<economy::Item>(request.item & 0x3fu);
        const int roleId = static_cast<int>(player->role);

        auto ownsWeapon = [&](int weapon) {
            switch (weapon) {
                case 0:  return true;                      // starter pistol
                case 1:  return player->primary == 1;      // shotgun
                case 2:  return player->primary == 2;      // sniper
                case 9:  return player->sidearm == 1;      // pro pistol
                case 10: return player->primary == 3;      // RPG
                case 11: return player->primary == 4;      // gatling
                case 14: return player->primary == 5;      // flamethrower
                case 16: return player->primary == 6;      // grenade launcher
                case 15: return player->melee == economy::MELEE_SHIELD;
                default: return false;
            }
        };

        if (isUpgrade) {
            const int weapon = request.item & 0x3fu;
            const uint16_t upgrade = request.upgrade;
            if (weapon < 0 || weapon >= weapon_defs::kWeaponCount) return;
            if ((weapon_defs::upgradeMaskForWeapon(weapon) & upgrade) == 0) return;
            if (!weapon_defs::allowedInMode(weapon, player->gameMode)) return;
            if (!ownsWeapon(weapon)) return;
            if ((player->upgrades[weapon] & upgrade) != 0) return;
            if (weapon_defs::upgradeConflicts(player->upgrades[weapon], upgrade)) return;
            const int cost = economic ? roles::upgradePriceFor(roleId, upgrade) : 0;
            if (economic && player->money < cost) return;
            player->upgrades[weapon] |= upgrade;
            if (economic) {
                player->money = static_cast<uint16_t>(player->money - cost);
            }
            if (sendEconomy) sendEconomy(player);
            std::cout << "[Economy] Player " << player->id
                      << " bought upgrade " << static_cast<int>(upgrade)
                      << " for weapon " << weapon << std::endl;
            return;
        }

        // Ammunition is bought per weapon from its upgrade panel. The weapon
        // list is checked against weapon_defs (rifle rounds vs. RPG warheads).
        const int ammoType = weapon_defs::itemAmmoType(static_cast<int>(item));
        if (!isSell && ammoType >= 0) {
            const int weapon = request.weapon < weapon_defs::kWeaponCount
                                   ? request.weapon
                                   : player->weaponId;
            if (weapon < 0 || weapon >= weapon_defs::kWeaponCount) return;
            if (!weapon_defs::ammoAllowedForWeapon(weapon, ammoType)) return;
            if (!ownsWeapon(weapon)) return;
            if (!roles::allowsAmmoInMode(roleId, ammoType, player->gameMode)) return;
            if (economic && player->ammo[weapon] == ammoType) return;
            const int cost = economic ? roles::priceFor(roleId, item) : 0;
            if (economic && (cost < 0 || player->money < cost)) return;
            player->ammo[weapon] = static_cast<uint8_t>(ammoType);
            if (economic) {
                player->money = static_cast<uint16_t>(player->money - cost);
            }
            if (sendEconomy) sendEconomy(player);
            std::cout << "[Economy] Player " << player->id
                      << " loaded ammo " << ammoType
                      << " for weapon " << weapon << std::endl;
            return;
        }

        if (isSell) {
            // Sell: refund the full price and drop the item from the loadout.
            int refund = 0;
            switch (item) {
                case economy::ITEM_KEVLAR:
                    if (player->armor <= 0) return;
                    refund = roles::priceFor(roleId, item); player->armor = 0; break;
                case economy::ITEM_DEFUSE_KIT:
                    if (!player->defuseKit) return;
                    refund = roles::priceFor(roleId, item); player->defuseKit = false; break;
                case economy::ITEM_PRIMARY_SHOTGUN:
                    if (player->primary != 1) return;
                    refund = roles::priceFor(roleId, item); player->primary = 0; break;
                case economy::ITEM_PRIMARY_SNIPER:
                    if (player->primary != 2) return;
                    refund = roles::priceFor(roleId, item); player->primary = 0; break;
                case economy::ITEM_PRIMARY_RPG:
                    if (player->primary != 3) return;
                    refund = roles::priceFor(roleId, item); player->primary = 0; break;
                case economy::ITEM_PRIMARY_GATLING:
                    if (player->primary != 4) return;
                    refund = roles::priceFor(roleId, item); player->primary = 0; break;
                case economy::ITEM_PRIMARY_FLAMETHROWER:
                    if (player->primary != 5) return;
                    refund = roles::priceFor(roleId, item); player->primary = 0; break;
                case economy::ITEM_PRIMARY_GRENADE_LAUNCHER:
                    if (player->primary != 6) return;
                    refund = roles::priceFor(roleId, item); player->primary = 0; break;
                case economy::ITEM_SIDEARM_PRO_PISTOL:
                    if (player->sidearm != 1) return;
                    refund = roles::priceFor(roleId, item); player->sidearm = 0; break;
                case economy::ITEM_MELEE_AXE:
                    if (player->melee != economy::MELEE_AXE) return;
                    refund = roles::priceFor(roleId, item); player->melee = economy::MELEE_KNIFE; break;
                case economy::ITEM_MELEE_MACE:
                    if (player->melee != economy::MELEE_MACE) return;
                    refund = roles::priceFor(roleId, item); player->melee = economy::MELEE_KNIFE; break;
                case economy::ITEM_MELEE_LUNGE:
                    if (player->melee != economy::MELEE_LUNGE) return;
                    refund = roles::priceFor(roleId, item); player->melee = economy::MELEE_KNIFE; break;
                case economy::ITEM_MELEE_SHIELD:
                    if (player->melee != economy::MELEE_SHIELD) return;
                    refund = roles::priceFor(roleId, item); player->melee = economy::MELEE_KNIFE; break;
                case economy::ITEM_HE_GRENADE:
                    if (!player->hasHEGrenade) return;
                    refund = roles::priceFor(roleId, item); player->hasHEGrenade = false; break;
                case economy::ITEM_FLASHBANG:
                    if (!player->hasFlashbang) return;
                    refund = roles::priceFor(roleId, item); player->hasFlashbang = false; break;
                case economy::ITEM_GRENADE_AP_MINE:
                    if (!player->hasAPMine) return;
                    refund = roles::priceFor(roleId, item); player->hasAPMine = false; break;
                case economy::ITEM_SMOKE_GRENADE:
                    if (!player->hasSmokeGrenade) return;
                    refund = roles::priceFor(roleId, item); player->hasSmokeGrenade = false; break;
                default:
                    return;
            }
            if (economic) {
                player->money = static_cast<uint16_t>(std::min<int>(
                    economy::kMaxMoney, player->money + refund));
            }
            if (sendEconomy) sendEconomy(player);
            std::cout << "[Economy] Player " << player->id << " sold item "
                      << static_cast<int>(item) << std::endl;
            return;
        }
        // Mode restrictions (for example APHE is bomb-defusal only) are
        // shared with the client buy menu through the weapon table.
        if (!weapon_defs::itemAllowedInMode(static_cast<int>(item),
                                            player->gameMode)) {
            return;
        }
        const int cost = economic ? roles::priceFor(roleId, item) : 0;
        if (economic && (cost < 0 || player->money < cost)) return;

        // Class-shop options: only the matching role may buy them, once per
        // item. Instant upgrades are mirrored into the authoritative loadout.
        if (roles::isRoleItem(item)) {
            if (!roles::valid(roleId) ||
                !roles::isRoleShopItem(roleId, item)) return;
            const uint16_t bit = roles::roleItemMask(item);
            if ((player->roleItems & bit) != 0) return;
            switch (item) {
                case economy::ITEM_ROLE_THERMAL_SCOPE:
                    player->upgrades[2] = static_cast<uint16_t>(
                        player->upgrades[2] | weapon_defs::UPG_THERMAL_SCOPE);
                    break;
                case economy::ITEM_ROLE_DRUM_MAGS:
                    for (int w : {0, 9, 2}) {
                        player->upgrades[w] = static_cast<uint16_t>(
                            (player->upgrades[w] & ~weapon_defs::UPG_EXTENDED_MAG) |
                            weapon_defs::UPG_DRUM_MAG);
                    }
                    break;
                case economy::ITEM_ROLE_APHE_ROUNDS:
                    player->ammo[2] = static_cast<uint8_t>(ammo::APHE);
                    break;
                case economy::ITEM_ROLE_JUGGERNAUT_ARMOR:
                    player->armor = 100;
                    break;
                default:
                    break;
            }
            player->roleItems = static_cast<uint16_t>(player->roleItems | bit);
            if (economic) {
                player->money = static_cast<uint16_t>(std::max(0, player->money - cost));
            }
            if (sendEconomy) sendEconomy(player);
            std::cout << "[Economy] Player " << player->id
                      << " bought class item " << static_cast<int>(item)
                      << " ($" << player->money << " left)" << std::endl;
            return;
        }

        switch (item) {
            case economy::ITEM_KEVLAR:
                if (economic && player->armor >= 100) return;
                player->armor = 100;
                break;
            case economy::ITEM_DEFUSE_KIT:
                if (economic && player->defuseKit) return;
                player->defuseKit = true;
                break;
            case economy::ITEM_PRIMARY_SHOTGUN:
                if (economic && player->primary == 1) return;
                player->primary = 1;
                break;
            case economy::ITEM_PRIMARY_SNIPER:
                if (economic && player->primary == 2) return;
                player->primary = 2;
                break;
            case economy::ITEM_PRIMARY_RPG:
                if (economic && player->primary == 3) return;
                player->primary = 3;
                break;
            case economy::ITEM_PRIMARY_GATLING:
                if (economic && player->primary == 4) return;
                player->primary = 4;
                break;
            case economy::ITEM_PRIMARY_FLAMETHROWER:
                if (economic && player->primary == 5) return;
                player->primary = 5;
                break;
            case economy::ITEM_PRIMARY_GRENADE_LAUNCHER:
                if (economic && player->primary == 6) return;
                player->primary = 6;
                break;
            case economy::ITEM_SIDEARM_PISTOL:
                player->sidearm = 0;
                break;
            case economy::ITEM_SIDEARM_PRO_PISTOL:
                if (economic && player->sidearm == 1) return;
                player->sidearm = 1;
                break;
            case economy::ITEM_HE_GRENADE:
                if (economic && player->hasHEGrenade) return;
                // Max grenade types total.
                if (economic && (int(player->hasFlashbang) + int(player->hasAPMine) + int(player->hasSmokeGrenade)) >= roles::grenadeTypeLimit(static_cast<roles::Role>(player->role))) return;
                player->hasHEGrenade = true;
                player->hePieces = static_cast<uint8_t>(std::min<int>(
                    economy::kMaxGrenadePieces, player->hePieces + 1));
                break;
            case economy::ITEM_FLASHBANG:
                if (economic && player->hasFlashbang) return;
                // Max grenade types total.
                if (economic && (int(player->hasHEGrenade) + int(player->hasAPMine) + int(player->hasSmokeGrenade)) >= roles::grenadeTypeLimit(static_cast<roles::Role>(player->role))) return;
                player->hasFlashbang = true;
                player->flashbangPieces = static_cast<uint8_t>(std::min<int>(
                    economy::kMaxGrenadePieces, player->flashbangPieces + 1));
                break;
            case economy::ITEM_GRENADE_AP_MINE:
                if (economic && player->hasAPMine) return;
                // Max grenade types total.
                if (economic && (int(player->hasHEGrenade) + int(player->hasFlashbang) + int(player->hasSmokeGrenade)) >= roles::grenadeTypeLimit(static_cast<roles::Role>(player->role))) return;
                player->hasAPMine = true;
                player->apMinePieces = static_cast<uint8_t>(std::min<int>(
                    economy::kMaxGrenadePieces, player->apMinePieces + 1));
                break;
            case economy::ITEM_SMOKE_GRENADE:
                if (economic && player->hasSmokeGrenade) return;
                // Max grenade types total.
                if (economic && (int(player->hasHEGrenade) + int(player->hasFlashbang) + int(player->hasAPMine)) >= roles::grenadeTypeLimit(static_cast<roles::Role>(player->role))) return;
                player->hasSmokeGrenade = true;
                player->smokePieces = static_cast<uint8_t>(std::min<int>(
                    economy::kMaxGrenadePieces, player->smokePieces + 1));
                break;
            case economy::ITEM_MELEE_KNIFE:
                if (economic && player->melee == economy::MELEE_KNIFE) return;
                player->melee = economy::MELEE_KNIFE;
                break;
            case economy::ITEM_MELEE_AXE:
                if (economic && player->melee == economy::MELEE_AXE) return;
                player->melee = economy::MELEE_AXE;
                break;
            case economy::ITEM_MELEE_MACE:
                if (economic && player->melee == economy::MELEE_MACE) return;
                player->melee = economy::MELEE_MACE;
                break;
            case economy::ITEM_MELEE_LUNGE:
                if (economic && player->melee == economy::MELEE_LUNGE) return;
                player->melee = economy::MELEE_LUNGE;
                break;
            case economy::ITEM_MELEE_SHIELD:
                if (economic && player->melee == economy::MELEE_SHIELD) return;
                player->melee = economy::MELEE_SHIELD;
                break;
            default:
                return;
        }

        if (economic) {
            player->money = static_cast<uint16_t>(std::max(0, player->money - cost));
        }
        if (sendEconomy) sendEconomy(player);
        std::cout << "[Economy] Player " << player->id << " bought item "
                  << static_cast<int>(item)
                  << (economic ? " ($" + std::to_string(player->money) + " left)" : " (free)")
                  << std::endl;
    };
    // A one-use melee (lunge mine) was spent on the client. Drop it from the
    // authoritative loadout so it cannot be used twice after a rejoin.
    server.onMeleeUse = [&server, &sendEconomy](uint32_t playerId,
                                               const MeleeUsePacket& request) {
        ServerPlayer* player = server.getPlayer(playerId);
        if (!player || !player->active) return;
        if (player->gameMode != 2) return;   // free modes own everything anyway
        if (request.weapon != static_cast<uint8_t>(economy::ITEM_MELEE_LUNGE)) return;
        player->melee = economy::MELEE_KNIFE;
        if (sendEconomy) sendEconomy(player);
    };
    server.onBombInteract = [&bombManager](uint32_t playerId, uint8_t action) {
        bombManager.onBombInteract(playerId, action);
    };

    // A client picked a PvP class. Reject a role already held by a teammate
    // (no duplicates within a team) and relay the accepted pick to the map.
    server.onRolePick = [&server](uint32_t playerId, const RolePickPacket& request) {
        ServerPlayer* player = server.getPlayer(playerId);
        if (!player || !player->active) return;
        const int role = request.role;
        if (!roles::valid(role)) return;
        // Team modes keep one class per team; free-for-all deathmatch has no
        // teams, so duplicates are allowed.
        if (player->gameMode >= 1) {
            for (ServerPlayer* other : server.getPlayers()) {
                if (!other || other->id == playerId || !other->active) continue;
                if (other->team != player->team) continue;
                if (std::strcmp(other->mapName, player->mapName) != 0) continue;
                if (other->role == role) return;   // teammate already holds it
            }
        }
        if (player->role != static_cast<uint8_t>(role)) player->roleItems = 0;
        player->role = static_cast<uint8_t>(role);
        RoleStatePacket state{};
        state.header.magic = PACKET_MAGIC;
        state.header.type = PACKET_ROLE_STATE;
        state.playerId = playerId;
        state.role = static_cast<uint8_t>(role);
        server.broadcastToMap(player->mapName, &state, sizeof(state), 0);
    };

    // ── Server bots ──────────────────────────────────────────────────────────
    botManager.setBombInfoProvider([&bombManager](const std::string& mapName) {
        const ServerBombManager::Snapshot bomb = bombManager.snapshot(mapName);
        ServerBotManager::BombInfo info;
        info.valid = bomb.valid;
        info.roundActive = bomb.roundActive;
        info.planted = bomb.planted;
        info.defused = bomb.defused;
        info.exploded = bomb.exploded;
        info.position = bomb.position;
        info.plantingTeam = bomb.plantingTeam;
        info.attackingTeam = bomb.attackingTeam;
        info.movementFrozen = bomb.roundActive && bomb.roundAge < bomb.freezeTime;
        return info;
    });
    botManager.onDamage = [applyDamage](uint32_t shooterId, uint32_t victimId,
                                        uint16_t damage, uint8_t weaponId) {
        applyDamage(shooterId, victimId, static_cast<float>(damage), weaponId);
    };
    server.onProjectileSpawned = [&botManager](uint32_t ownerId,
                                               const ProjectileSpawnPacket& packet) {
        botManager.onProjectileSpawned(ownerId, packet);
    };
    server.onRoundStarted = [&botManager, &bombManager,
                             &reviveHumansOnMap, &resetHumanEconomyOnMap](
                                const std::string& mapName,
                                int gameMode, int attackingTeam,
                                int matchFormat,
                                bool freshMatch) {
        bombManager.onRoundStart(mapName, gameMode, attackingTeam, matchFormat,
                                 freshMatch);
        reviveHumansOnMap(mapName);
        resetHumanEconomyOnMap(mapName, freshMatch);
        botManager.startRound(mapName, gameMode);
    };

    if (botCount > 0) {
        ServerBotManager::Config botConfig;
        botConfig.count = botCount;
        botConfig.accuracy = botAccuracy;
        botConfig.defaultMap = defaultMap;
        botConfig.friendlyFire = friendlyFire;
        botManager.init(server, botConfig);
    }

    // Server-owned round transitions: revive the humans on that map and let
    // the bots start the new round too. Clients follow the BombState packet.
    bombManager.onRoundRestart = [&botManager, &reviveHumansOnMap,
                                  &resetHumanEconomyOnMap](
                                     const std::string& mapName, int gameMode) {
        reviveHumansOnMap(mapName);
        resetHumanEconomyOnMap(mapName, false);
        botManager.startRound(mapName, gameMode);
    };

    // Pre-match setup: apply team / bot allocation and tell everyone the new
    // limits. Accuracy is clamped to the server's configured maximum.
    server.onLobbySetup = [&server, &botManager, &broadcastLobbyStates,
                           &startReadyLobbies, &teamKills, &broadcastMatchState,
                           botAccuracy](uint32_t playerId,
                                        const LobbySetupPacket& setup) {
        // A player merely leaving a lobby must not overwrite the bot split of
        // the setup they were looking at. Fresh-match packets still carry the
        // authoritative values used when the map starts.
        if (setup.inLobby != 0 || setup.freshMatch != 0) {
            const bool undeadMode = setup.gameMode == 3;
            botManager.applyTeamSetup(
                server,
                undeadMode ? 0 : static_cast<int>(setup.botsTeamA),
                undeadMode ? 0 : static_cast<int>(setup.botsTeamB),
                std::min(setup.botAccuracy / 100.0f, botAccuracy));
        }
        // Echo the new team back to the client (and the other players on the
        // map): PlayerState is where the client learns its authoritative team.
        if (ServerPlayer* player = server.getPlayer(playerId)) {
            if (setup.freshMatch) {
                teamKills[std::string(player->mapName)] = {0, 0};
                broadcastMatchState(player->mapName, 0, 0);
            }
            server.broadcastPlayerStateToMap(
                playerId, player->mapName, player->position, player->velocity,
                player->yaw, player->pitch, player->health, player->isDead, true);
        }
        broadcastLobbyStates();
        startReadyLobbies();
    };

    // Main server loop
    auto lastTime = std::chrono::steady_clock::now();
    auto lastLobbyBroadcast = lastTime;
    std::map<uint32_t, std::chrono::steady_clock::time_point> deadSince;
    
    while (server.isRunning()) {
        auto now = std::chrono::steady_clock::now();
        float deltaTime = std::chrono::duration<float>(now - lastTime).count();
        lastTime = now;
        
        // Update all player cooldowns and spawn protection
        for (auto* player : server.getPlayers()) {
            if (player->shootCooldown > 0.0f) {
                player->shootCooldown -= deltaTime;
            }
            if (player->spawnProtection > 0.0f) {
                player->spawnProtection -= deltaTime;
                if (player->spawnProtection < 0.0f) player->spawnProtection = 0.0f;
            }
        }
        
        server.update(deltaTime);

        // Lobby rosters are refreshed twice a second so clients that open map
        // selection always see the current setups (and a lost UDP update is
        // repaired). The same tick starts any lobby whose members are all ready.
        if (std::chrono::duration<float>(now - lastLobbyBroadcast).count() >= 0.5f) {
            lastLobbyBroadcast = now;
            startReadyLobbies();
            broadcastLobbyStates();
        }

        // The bomb is authoritative: advance plant/defuse timers, explode /
        // defuse, and broadcast the new state before the bots make decisions
        // from it. Bots auto-interact once they reach a site / the bomb.
        bombManager.update(deltaTime, server);

        // Bots run their own AI / movement / respawn bookkeeping. In round
        // based modes dead bots stay dead until the next explicit round start.
        botManager.update(deltaTime, server);

        // Respawn dead players after a short delay in deathmatch and team
        // deathmatch. Bomb defusal keeps the body dead and invisible until the
        // client starts the next round and reports itself alive.
        // Bots are excluded: the bot manager owns their respawns.
        for (ServerPlayer* player : server.getPlayers()) {
            if (player->isBot) continue;
            if (!player->isDead) {
                deadSince.erase(player->id);
                continue;
            }

            // The player is browsing a menu over the match: keep the body in
            // the game but do not respawn until the client is back in the
            // round (it reports inMenu=0 again).
            if (player->inMenu) continue;

            const bool roundBased = player->gameMode == 2;
            if (roundBased) continue;

            const auto it = deadSince.find(player->id);
            if (it == deadSince.end()) {
                deadSince[player->id] = now;
                continue;   // let the death state reach the victim first
            }
            if (std::chrono::duration<float>(now - it->second).count() < 2.0f) continue;

            // The client spawns on its map (clear of geometry) and moves from
            // there; the server keeps the death state and lets the client pick
            // the next spawn point.
            player->velocity = glm::vec3(0.0f);
            player->health = 100.0f;
            player->isDead = false;
            player->spawnProtection = 1.0f;
            if (player->gameMode != 2) {
                player->armor = 0;
                player->defuseKit = false;
            }
            deadSince.erase(player->id);

            std::cout << "[Server] Player " << player->id << " respawned" << std::endl;
            server.broadcastPlayerStateToMap(
                player->id, player->mapName, player->position, player->velocity,
                player->yaw, player->pitch, player->health, player->isDead, true);
        }
        
        // A map with no humans is a finished/abandoned match: next time
        // players arrive there, the team scoreboard starts from zero.
        for (auto it = teamKills.begin(); it != teamKills.end();) {
            bool anyHuman = false;
            for (ServerPlayer* player : server.getPlayers()) {
                if (player->active && !player->isBot && it->first == player->mapName) {
                    anyHuman = true;
                    break;
                }
            }
            if (!anyHuman) it = teamKills.erase(it);
            else ++it;
        }

        // Small sleep to prevent 100% CPU usage
        // std::this_thread::sleep_for works on Linux and Windows (usleep /
        // <unistd.h> do not exist under MSVC); the server links Threads.
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    
    return 0;
}
