/**
 * @file game_vehicles.cpp
 * @brief Free-play drivable vehicles: seats, driving, weapons and rendering.
 */
#include "game.hpp"
#include "../ui/ui_helpers.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <utility>

namespace vehicles {

namespace {

const Spec kSpecs[TYPE_COUNT] = {
    // F-IC: base infantry carrier
    {"f_ic", "F-IC INFANTRY CARRIER",
     "assets/models/vehicles/f_ic.glb", nullptr,
     1.15f, 3.15f, 2.60f, 0.50f,
     14.0f, 6.0f, 7.0f, 12.0f, 1.5f,
     28.0f, 72.0f, 2.0f,
     {0.32f, 1.60f, 0.36f}, {0.0f, 2.72f, -0.55f}, 2.5f,
     false, true, {-0.003f, 0.0f, -0.971f}, {-0.003f, 2.306f, -0.106f},
     0.10f, 220.0f, 5.0f, 6, 0.012f, true, 1.4f,
     65.0f, 55.0f, 50.0f, 25.0f, ammo::AP,
     false, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
     {0.0f, 0.0f, 0.0f}},
    // F-UC: command / utility variant
    {"f_uc", "F-UC UTILITY VEHICLE",
     "assets/models/vehicles/f_uc.glb", nullptr,
     1.15f, 2.55f, 2.90f, 0.50f,
     15.0f, 6.0f, 7.5f, 12.0f, 1.5f,
     30.0f, 74.0f, 2.0f,
     {0.32f, 1.60f, 0.36f}, {-0.074f, 2.60f, -0.20f}, 2.5f,
     false, true, {-0.074f, 0.0f, -0.274f}, {-0.074f, 2.188f, 0.853f},
     0.09f, 225.0f, 5.0f, 6, 0.010f, true, 1.4f,
     65.0f, 55.0f, 50.0f, 25.0f, ammo::AP,
     false, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
     {0.0f, 0.0f, 0.0f}},
    // F-AT: anti-tank variant (turreted gun)
    {"f_at", "F-AT ANTI-TANK",
     "assets/models/vehicles/f_at.glb", nullptr,
     1.28f, 2.60f, 3.40f, 0.50f,
     13.0f, 5.5f, 6.5f, 12.0f, 1.6f,
     28.0f, 68.0f, 2.0f,
     {0.32f, 1.60f, 0.36f}, {-0.031f, 3.00f, -0.45f}, 2.6f,
     false, true, {-0.031f, 0.0f, -0.828f}, {-0.031f, 2.200f, 2.050f},
     1.15f, 180.0f, 4.0f, 5, 0.0f, false, 2.0f,
     70.0f, 60.0f, 50.0f, 25.0f, ammo::APHE,
     true, {-0.26f, 2.58f, -0.72f}, {-0.26f, 2.98f, -0.86f},
     {-0.3933f, 2.65f, -0.3781f}, {-0.3930f, 2.7852f, 0.3791f}},
    // Sisu GTP 4x4
    {"sisu_gtp", "SISU GTP 4X4",
     "assets/models/vehicles/sisu_gtp.glb", nullptr,
     1.38f, 3.25f, 2.64f, 0.63f,
     15.0f, 6.0f, 8.0f, 13.0f, 1.5f,
     32.0f, 68.0f, 2.0f,
     {0.42f, 2.16f, 0.15f}, {-0.42f, 2.06f, 0.15f}, 2.8f,
     false, false, {0.0f, 2.0f, 0.0f}, {0.0f, 2.10f, 2.05f},
     0.09f, 240.0f, 5.0f, 6, 0.010f, true, 1.7f,
     80.0f, 70.0f, 55.0f, 35.0f, ammo::AP,
     false, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
     {0.0f, 0.0f, 0.0f}},
    // Centauro 2 (P) tank destroyer
    {"centauro_2", "CENTAURO 2 (P)",
     "assets/models/vehicles/centauro_2.glb",
     "assets/models/vehicles/centauro_interior.glb",
     1.72f, 4.25f, 4.50f, 0.63f,
     28.0f, 8.3f, 6.5f, 12.0f, 1.2f,
     26.0f, 46.0f, 2.2f,
     {-0.42f, 1.72f, 0.65f}, {0.42f, 2.60f, 0.65f}, 3.0f,
     true, true, {0.0f, 0.0f, -0.90f}, {0.0f, 2.481f, 4.228f},
     5.00f, 260.0f, 4.0f, 5, 0.0f, false, 3.2f,
     75.0f, 60.0f, 50.0f, 30.0f, ammo::SABOT,
     true, {-0.42f, 1.82f, 0.15f}, {-0.45f, 3.72f, -1.45f},
     {-0.45f, 3.54f, -1.10f}, {-0.4482f, 3.5389f, 0.0979f}},
    // Vespa 150 TAP: scooter with a driver-operated M20 anti-tank rifle.
    {"vespa_150_tap", "VESPA 150 TAP",
     "assets/models/vehicles/vespa_150_tap.glb", nullptr,
     0.55f, 1.45f, 1.35f, 0.24f,
     16.0f, 3.0f, 5.5f, 9.0f, 1.2f,
     30.0f, 110.0f, 1.5f,
     {0.0f, 1.48f, 0.02f}, {0.0f, 1.48f, 0.02f}, 1.2f,
     false, false, {0.0f, 0.0f, 0.0f}, {0.3498f, 1.0528f, 1.4282f},
     1.8f, 220.0f, 4.0f, 5, 0.0f, false, 1.0f,
     10.0f, 6.0f, 6.0f, 4.0f, ammo::SABOT,
     false, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
     {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
     true, 2.6f, 8.5f, 3.0f, 0.28f},
};

} // namespace

const Spec& spec(Type type) {
    if (type < 0 || type >= TYPE_COUNT) return kSpecs[0];
    return kSpecs[type];
}

int typeFromId(const std::string& id) {
    for (int i = 0; i < TYPE_COUNT; ++i) {
        if (id == kSpecs[i].id) return i;
    }
    return -1;
}

bool isFSeries(Type type) {
    return type == F_IC || type == F_UC || type == F_AT;
}

Type nextVariation(Type type) {
    if (type == F_IC) return F_UC;
    if (type == F_UC) return F_AT;
    return type;
}

int seatCount(Type type) {
    switch (type) {
        case F_IC:
        case F_UC:
        case SISU_GTP:   return 4; // driver + gunner/passengers
        case F_AT:       return 5; // driver + gunner + commander + 2 passengers
        case CENTAURO_2: return 3; // driver + gunner + commander
        case VESPA_150_TAP: return 1; // driver operates the rifle
        default:         return 1;
    }
}

SeatRole seatRole(Type type, int seat) {
    if (seat <= 0 || type == VESPA_150_TAP) return SEAT_DRIVER;
    if (type == SISU_GTP) return SEAT_PASSENGER;
    if (seat == 1) return SEAT_GUNNER;
    if ((type == F_AT || type == CENTAURO_2) && seat == 2)
        return SEAT_COMMANDER;
    return SEAT_PASSENGER;
}

int commanderSeatIndex(Type type) {
    return (type == F_AT || type == CENTAURO_2) ? 2 : -1;
}

const char* seatName(Type type, int seat) {
    switch (seatRole(type, seat)) {
        case SEAT_DRIVER:    return "DRIVER";
        case SEAT_GUNNER:    return "GUNNER";
        case SEAT_COMMANDER: return "COMMANDER";
        case SEAT_PASSENGER:
        default: {
            static const char* const kNames[kMaxSeats] = {
                "PASSENGER 1", "PASSENGER 2", "PASSENGER 3",
                "PASSENGER 4", "PASSENGER 5"
            };
            int number = 0;
            for (int i = 0; i <= seat && i < seatCount(type); ++i) {
                if (seatRole(type, i) == SEAT_PASSENGER) ++number;
            }
            return kNames[std::clamp(number - 1, 0, kMaxSeats - 1)];
        }
    }
}

glm::vec3 seatEye(Type type, const Spec& sp, int seat, bool cupolaOpen) {
    const SeatRole role = seatRole(type, seat);
    if (role == SEAT_DRIVER) return sp.driverEye;
    if (role == SEAT_GUNNER) return sp.gunnerEye;
    if (role == SEAT_COMMANDER) {
        return cupolaOpen ? sp.commanderEyeOpen : sp.commanderEyeClosed;
    }
    if (type == SISU_GTP) {
        if (seat == 1) return {-0.42f, 2.06f, 0.15f};  // front right
        if (seat == 2) return { 0.42f, 1.97f, -1.05f}; // rear left
        return { -0.42f, 1.97f, -1.05f};               // rear right
    }
    // F-series: front right passenger and rear left passenger.
    if (type == F_AT) {
        if (seat == 3) return {-0.32f, 1.60f, 0.36f};
        return {0.32f, 1.56f, -0.80f};
    }
    if (seat == 2) return {-0.32f, 1.60f, 0.36f};
    return {0.32f, 1.56f, -0.80f};
}

const char* moduleName(int module) {
    static const char* const kNames[MODULE_COUNT] = {
        "ENGINE", "TRANSMISSION", "TRACK L", "TRACK R", "DRIVER",
        "GUN BREECH", "TURRET RING", "AMMO RACK", "FUEL TANK", "OPTICS"
    };
    if (module < 0 || module >= MODULE_COUNT) return "?";
    return kNames[module];
}

float moduleMaxHealth(int module) {
    switch (module) {
        case MODULE_ENGINE:        return 110.0f;
        case MODULE_TRANSMISSION:  return 90.0f;
        case MODULE_TRACK_LEFT:
        case MODULE_TRACK_RIGHT:   return 85.0f;
        case MODULE_DRIVER:        return 80.0f;
        case MODULE_GUN_BREECH:    return 100.0f;
        case MODULE_TURRET_RING:   return 90.0f;
        case MODULE_AMMO_RACK:     return 70.0f;
        case MODULE_FUEL_TANK:     return 75.0f;
        case MODULE_OPTICS:        return 45.0f;
        default:                   return 100.0f;
    }
}

int ammoOptionCount(Type type) {
    switch (type) {
        case F_IC:
        case F_UC:        return 3;
        case SISU_GTP:    return 0;
        case F_AT:        return 3;
        case CENTAURO_2:  return 4;
        case VESPA_150_TAP: return 2;
        default:          return 1;
    }
}

const AmmoOption& ammoOption(Type type, int index) {
    static const AmmoOption kMounts[3] = {
        {ammo::AP, "AP"},
        {ammo::APCR, "APCR"},
        {ammo::FMJ, "FMJ"}
    };
    static const AmmoOption kAt[3] = {
        {ammo::APHE, "APHE"},
        {ammo::APCR, "APCR"},
        {ammo::HE, "HE"}
    };
    static const AmmoOption kCentauro[4] = {
        {ammo::APCR, "DM53 APFSDS"},
        {ammo::SABOT, "CL3143 APFSDS"},
        {ammo::HEAT, "DM12A1 HEATFS"},
        {ammo::HE, "F1 HE"}
    };
    static const AmmoOption kVespa[2] = {
        {ammo::SABOT, "75MM AP"},
        {ammo::HEAT, "75MM HEAT"}
    };
    if (type == VESPA_150_TAP) {
        index = std::clamp(index, 0, 1);
        return kVespa[index];
    }
    if (type == F_AT) {
        index = std::clamp(index, 0, 2);
        return kAt[index];
    }
    if (type == CENTAURO_2) {
        index = std::clamp(index, 0, 3);
        return kCentauro[index];
    }
    if (type == F_IC || type == F_UC || type == SISU_GTP) {
        index = std::clamp(index, 0, 2);
        return kMounts[index];
    }
    static const AmmoOption kFallback = {ammo::AP, "AP"};
    return kFallback;
}

} // namespace vehicles

// ---------------------------------------------------------------------------
// Armour & module helpers
// ---------------------------------------------------------------------------

namespace {

glm::vec3 worldToVehicleLocal(const vehicles::Vehicle& v, const glm::vec3& world) {
    const float yaw = glm::radians(v.yaw);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const glm::vec3 d = world - v.position;
    return glm::vec3(d.x * sy - d.z * cy, d.y, d.x * cy + d.z * sy);
}

glm::vec3 worldDirToVehicleLocal(const vehicles::Vehicle& v, const glm::vec3& dir) {
    const float yaw = glm::radians(v.yaw);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    return glm::vec3(dir.x * sy - dir.z * cy, dir.y, dir.x * cy + dir.z * sy);
}

void moduleLocalBox(const vehicles::Spec& sp, int module,
                    glm::vec3& center, glm::vec3& half) {
    const float W = sp.halfWidth;
    const float L = sp.halfLength;
    const float H = sp.height;
    switch (module) {
        case vehicles::MODULE_ENGINE:
            center = {0.0f, 0.34f * H, -0.58f * L};
            half = {0.34f * W, 0.22f * H, 0.26f * L};
            break;
        case vehicles::MODULE_TRANSMISSION:
            center = {0.0f, 0.28f * H, -0.28f * L};
            half = {0.27f * W, 0.18f * H, 0.20f * L};
            break;
        case vehicles::MODULE_TRACK_LEFT:
        case vehicles::MODULE_TRACK_RIGHT: {
            const float sx = module == vehicles::MODULE_TRACK_LEFT ? -1.0f : 1.0f;
            center = {sx * 0.80f * W, 0.18f * H, 0.0f};
            half = {0.22f * W, 0.20f * H, 0.92f * L};
            break;
        }
        case vehicles::MODULE_DRIVER:
            center = {sp.driverEye.x, sp.driverEye.y * 0.72f, sp.driverEye.z};
            half = {0.30f * W, 0.24f * H, 0.22f * L};
            break;
        case vehicles::MODULE_GUN_BREECH:
            center = {0.0f, 0.62f * H, 0.12f * L};
            half = {0.30f * W, 0.18f * H, 0.26f * L};
            break;
        case vehicles::MODULE_TURRET_RING:
            center = {0.0f, 0.54f * H, 0.0f};
            half = {0.48f * W, 0.14f * H, 0.20f * L};
            break;
        case vehicles::MODULE_AMMO_RACK:
            center = {0.36f * W, 0.42f * H, -0.18f * L};
            half = {0.25f * W, 0.22f * H, 0.22f * L};
            break;
        case vehicles::MODULE_FUEL_TANK:
            center = {-0.42f * W, 0.38f * H, -0.34f * L};
            half = {0.24f * W, 0.20f * H, 0.24f * L};
            break;
        case vehicles::MODULE_OPTICS:
            center = {sp.driverEye.x * 0.6f, 0.80f * H, 0.36f * L};
            half = {0.24f * W, 0.10f * H, 0.16f * L};
            break;
        default:
            center = {0.0f, 0.5f * H, 0.0f};
            half = {W, 0.5f * H, L};
            break;
    }
}

int selectVehicleModule(const vehicles::Spec& sp, const glm::vec3& localHit) {
    const float W = sp.halfWidth;
    const float H = sp.height;
    // Running gear first: low side hits take out tracks/wheels.
    if (localHit.y < 0.38f * H && std::abs(localHit.x) > 0.58f * W) {
        return localHit.x < 0.0f ? vehicles::MODULE_TRACK_LEFT
                                 : vehicles::MODULE_TRACK_RIGHT;
    }
    int bestModule = vehicles::MODULE_DRIVER;
    float bestScore = 1.0e9f;
    for (int m = 0; m < vehicles::MODULE_COUNT; ++m) {
        if (m == vehicles::MODULE_TRACK_LEFT || m == vehicles::MODULE_TRACK_RIGHT)
            continue;
        glm::vec3 c, h;
        moduleLocalBox(sp, m, c, h);
        const glm::vec3 d = localHit - c;
        const glm::vec3 q(std::max(0.0f, std::abs(d.x) - h.x),
                          std::max(0.0f, std::abs(d.y) - h.y),
                          std::max(0.0f, std::abs(d.z) - h.z));
        float score = glm::length(q);
        if (score < 1e-4f) {
            const glm::vec3 n = glm::abs(d) / glm::max(h, glm::vec3(0.001f));
            score = -(1.0f + 0.01f * (n.x + n.y + n.z));
        }
        if (score < bestScore) {
            bestScore = score;
            bestModule = m;
        }
    }
    return bestModule;
}

float armorForDirection(const vehicles::Spec& sp, const glm::vec3& localDir) {
    if (std::abs(localDir.y) > 0.65f) return sp.armorTop;
    if (std::abs(localDir.z) >= std::abs(localDir.x)) {
        return localDir.z < 0.0f ? sp.armorFront : sp.armorRear;
    }
    return sp.armorSide;
}

bool projectileIsKinetic(int type) {
    return type == 0 || type == 3 || type == 4 || type == 6;
}

constexpr float kCommanderMgMaxYaw = 60.0f;
const glm::vec3 kM20MuzzleLocal(0.0f, 0.0f, 1.27750f);

glm::mat4 m20AimTransform(const glm::vec3& center, float yawDeg,
                          float pitchDeg) {
    const float yaw = glm::radians(yawDeg);
    const float pitch = glm::radians(pitchDeg);
    const glm::vec3 fwd(std::cos(yaw) * std::cos(pitch),
                        std::sin(pitch),
                        std::sin(yaw) * std::cos(pitch));
    glm::vec3 left = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), fwd);
    if (glm::length(left) < 1e-4f) left = glm::vec3(0.0f, 0.0f, -1.0f);
    left = glm::normalize(left);
    const glm::vec3 up = glm::normalize(glm::cross(fwd, left));
    glm::mat4 m(1.0f);
    m[0] = glm::vec4(left, 0.0f);
    m[1] = glm::vec4(up, 0.0f);
    m[2] = glm::vec4(fwd, 0.0f);
    m[3] = glm::vec4(center, 1.0f);
    return m;
}

bool ammoIsExplosive(ammo::Type type) {
    switch (type) {
        case ammo::HE:
        case ammo::HEAT:
        case ammo::APHE:
        case ammo::TANDEM:
            return true;
        default:
            return false;
    }
}

float projectilePenetrationScale(int type) {
    switch (type) {
        case 0:  return 0.35f;  // pistol bullet
        case 3:  return 0.20f;  // shotgun pellet
        case 4:  return 1.00f;  // sniper / anti-tank rifle
        case 6:  return 0.85f;  // gatling / vehicle MG
        case 5:  return 1.00f;  // RPG / cannon warhead
        default: return 1.00f;
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Model loading / spawning
// ---------------------------------------------------------------------------

void Game::initVehicleModels() {
    for (int i = 0; i < vehicles::TYPE_COUNT; ++i) {
        const vehicles::Spec& sp = vehicles::spec(static_cast<vehicles::Type>(i));
        auto model = std::make_unique<GltfModel>();
        if (!model->load(sp.modelPath)) {
            std::cerr << "[vehicles] " << sp.modelPath << ": " << model->error()
                      << std::endl;
            vehicleModels_[i].reset();
        } else {
            vehicleModels_[i] = std::move(model);
            std::cout << "[vehicles] " << sp.modelPath << std::endl;
        }
    }
    const vehicles::Spec& centauro =
        vehicles::spec(vehicles::CENTAURO_2);
    if (centauro.interiorPath && centauro.interiorPath[0]) {
        auto interior = std::make_unique<GltfModel>();
        if (!interior->load(centauro.interiorPath)) {
            std::cerr << "[vehicles] " << centauro.interiorPath << ": "
                      << interior->error() << std::endl;
        } else {
            centauroInteriorModel_ = std::move(interior);
            std::cout << "[vehicles] " << centauro.interiorPath << std::endl;
        }
    }
    {
        auto rifle = std::make_unique<GltfModel>();
        const char* riflePath = "assets/models/vehicles/vespa_m20_rifle.glb";
        if (!rifle->load(riflePath)) {
            std::cerr << "[vehicles] " << riflePath << ": " << rifle->error()
                      << std::endl;
        } else {
            m20RifleModel_ = std::move(rifle);
            std::cout << "[vehicles] " << riflePath << std::endl;
        }
    }
    for (int i = 0; i < vehicles::kMaxActive; ++i) {
        vehicleList_[i] = vehicles::Vehicle{};
    }
    vehicleCount_ = 0;
    activeVehicle_ = -1;
    activeDeployedRifle_ = -1;
    for (DeployedRifle& r : deployedRifles_) r = DeployedRifle{};
}

bool Game::vehiclesAvailable() const {
    if (!currentMap) return false;
    if (currentGameMode == UNDEAD) return false;
    // Multiplayer matches support vehicles on any non-Undead map/mode; the
    // original offline restriction keeps them free-play-only locally.
    if (networkClient &&
        (networkClient->isConnected() || networkClient->isConnecting())) {
        return true;
    }
    return matchFormat_ == MATCH_FREE_PLAY;
}

void Game::resetVehiclesForMap() {
    clearVehicleOccupancy();
    vehicleSeat_ = 0;
    vehicleInteractPressed_ = false;
    vehicleSeatPressed_ = false;
    vehicleUpgradePressed_ = false;
    vehicleCupolaPressed_ = false;
    vehicleThrottleInput_ = 0.0f;
    vehicleSteerInput_ = 0.0f;
    vehicleAuxLookYaw_ = 0.0f;
    vehicleAuxLookPitch_ = 0.0f;
    for (bool& held : vehicleAmmoKeyHeld_) held = false;
    for (bool& held : vehicleWeaponSlotHeld_) held = false;
    vehiclePassengerFireHeld_ = false;
    vehiclePassengerReloadHeld_ = false;
    vehicleCommanderFireHeld_ = false;
    vehicleToast_.clear();
    vehicleToastTimer_ = 0.0f;
    activeDeployedRifle_ = -1;
    for (DeployedRifle& rifle : deployedRifles_) rifle = DeployedRifle{};
    lastSentNetworkVehicle_ = -1;
    vehicleCount_ = 0;
    for (int i = 0; i < vehicles::kMaxActive; ++i) {
        vehicleList_[i] = vehicles::Vehicle{};
    }
    if (!vehiclesAvailable() || !currentMap) return;

    const auto& spawns = currentMap->getVehicleSpawns();
    for (const MapVehicleSpawn& spawn : spawns) {
        if (vehicleCount_ >= vehicles::kMaxActive) break;
        const int tid = vehicles::typeFromId(spawn.type);
        if (tid < 0) continue;
        if (!vehicleModels_[tid]) continue;
        vehicles::Vehicle& v = vehicleList_[vehicleCount_];
        v = vehicles::Vehicle{};
        v.resetModules();
        v.type = static_cast<vehicles::Type>(tid);
        v.active = true;
        v.position = spawn.position;
        v.yaw = spawn.yaw;
        v.spawnPosition = spawn.position;
        v.spawnYaw = spawn.yaw;
        // Rest on the floor below the authored point.
        float floorY = 0.0f;
        if (currentMap->getFloorBelow(spawn.position + glm::vec3(0.0f, 1.0f, 0.0f),
                                      0.6f, 6.0f, floorY)) {
            v.position.y = floorY + 0.02f;
        } else {
            v.position.y = spawn.position.y;
        }
        vehicleInstances_[vehicleCount_].init(vehicleModels_[tid].get());
        ++vehicleCount_;
    }
    if (vehicleCount_ > 0) {
        std::cout << "[vehicles] spawned " << vehicleCount_
                  << " vehicle(s) for free play" << std::endl;
    }
    flushPendingRemoteVehicleStates();
}

void Game::flushPendingRemoteVehicleStates() {
    if (pendingRemoteVehicleStates_.empty() || !currentMap ||
        mapLoader_.isLoading() || vehicleCount_ <= 0) {
        return;
    }
    auto pending = std::move(pendingRemoteVehicleStates_);
    pendingRemoteVehicleStates_.clear();
    for (const auto& entry : pending) {
        applyRemoteVehicleState(entry.second);
    }
}

void Game::clearVehicleOccupancy() {
    if (activeVehicle_ >= 0 && activeVehicle_ < vehicleCount_) {
        vehicles::Vehicle& v = vehicleList_[activeVehicle_];
        v.speed = 0.0f;
        v.steer = 0.0f;
    }
    activeVehicle_ = -1;
    vehicleSeat_ = 0;
    vehicleThrottleInput_ = 0.0f;
    vehicleSteerInput_ = 0.0f;
    vehicleAuxLookYaw_ = 0.0f;
    vehicleAuxLookPitch_ = 0.0f;
    vehiclePassengerFireHeld_ = false;
    vehiclePassengerReloadHeld_ = false;
    vehicleCommanderFireHeld_ = false;
}

bool Game::bodyBoxOverlapsVehicle(const glm::vec3& mn,
                                  const glm::vec3& mx) const {
    if (vehicleCount_ <= 0) return false;
    const float cx = (mn.x + mx.x) * 0.5f;
    const float cz = (mn.z + mx.z) * 0.5f;
    const float bx = (mx.x - mn.x) * 0.5f;
    const float bz = (mx.z - mn.z) * 0.5f;
    for (int i = 0; i < vehicleCount_; ++i) {
        const vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active) continue;
        const vehicles::Spec& sp = vehicles::spec(v.type);
        // Vertical separation (the player can stand on top, not inside).
        if (mx.y <= v.position.y + 0.02f ||
            mn.y >= v.position.y + sp.height - 0.02f) {
            continue;
        }
        const float yaw = glm::radians(v.yaw);
        const float cy = std::cos(yaw), sy = std::sin(yaw);
        // Vehicle local axes in the XZ plane: +X = (sy,-cy), +Z = (cy,sy).
        const float ux_x = sy, ux_z = -cy;
        const float uz_x = cy, uz_z = sy;
        const float dx = cx - v.position.x;
        const float dz = cz - v.position.z;
        const float hw = sp.halfWidth;
        const float hl = sp.halfLength;

        // Separating Axis Theorem: world X, world Z, vehicle X, vehicle Z.
        if (std::abs(dx) > hw * std::abs(ux_x) + hl * std::abs(uz_x) + bx)
            continue;
        if (std::abs(dz) > hw * std::abs(ux_z) + hl * std::abs(uz_z) + bz)
            continue;
        if (std::abs(dx * ux_x + dz * ux_z) >
            hw + bx * std::abs(ux_x) + bz * std::abs(ux_z))
            continue;
        if (std::abs(dx * uz_x + dz * uz_z) >
            hl + bx * std::abs(uz_x) + bz * std::abs(uz_z))
            continue;
        return true;
    }
    return false;
}

bool Game::vehicleHasRemoteOccupant(const vehicles::Vehicle& v) const {
    for (uint32_t id : v.remoteOccupants) {
        if (id != 0) return true;
    }
    return false;
}

bool Game::remoteIdInVehicle(uint32_t id) const {
    if (id == 0) return false;
    for (int i = 0; i < vehicleCount_; ++i) {
        const vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active) continue;
        for (uint32_t occupant : v.remoteOccupants) {
            if (occupant == id) return true;
        }
    }
    return false;
}

int Game::nearestVehicleIndex(float maxDistance) const {
    if (!vehiclesAvailable()) return -1;
    int best = -1;
    float bestDist = maxDistance;
    for (int i = 0; i < vehicleCount_; ++i) {
        const vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active || v.destroyed) continue;
        if (vehicleHasRemoteOccupant(v)) continue;
        const vehicles::Spec& sp = vehicles::spec(v.type);
        const float yaw = glm::radians(v.yaw);
        const float cy = std::cos(yaw), sy = std::sin(yaw);
        const float dx = playerPos.x - v.position.x;
        const float dz = playerPos.z - v.position.z;
        // local +X = left (sy, -cy), local +Z = forward (cy, sy)
        const float lx = dx * sy - dz * cy;
        const float lz = dx * cy + dz * sy;
        const float ex = std::max(0.0f, std::abs(lx) - sp.halfWidth);
        const float ez = std::max(0.0f, std::abs(lz) - sp.halfLength);
        const float dist = std::sqrt(ex * ex + ez * ez);
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
// Enter / exit / seats / upgrade
// ---------------------------------------------------------------------------

bool Game::enterVehicle(int index, int seat) {
    if (index < 0 || index >= vehicleCount_) return false;
    vehicles::Vehicle& v = vehicleList_[index];
    if (!v.active || v.destroyed) return false;
    if (vehicleHasRemoteOccupant(v)) {
        vehicleToast_ = "VEHICLE OCCUPIED BY ANOTHER PLAYER";
        vehicleToastTimer_ = 1.6f;
        return false;
    }
    const vehicles::Spec& sp = vehicles::spec(v.type);
    activeVehicle_ = index;
    vehicleSeat_ = std::clamp(seat, 0, vehicles::seatCount(v.type) - 1);
    const vehicles::SeatRole role = vehicles::seatRole(v.type, vehicleSeat_);
    v.speed = 0.0f;
    v.steer = 0.0f;
    playerVelocity = glm::vec3(0.0f);
    isJumping = false;
    inp.jumpHeld = false;
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;
    sniperScoped_ = false;
    camera.Zoom = role == vehicles::SEAT_DRIVER ? 68.0f
               : (role == vehicles::SEAT_GUNNER ? 55.0f : 65.0f);
    camera.Yaw = vehicles::wrapDegrees(
        v.yaw + ((role == vehicles::SEAT_GUNNER ||
                  role == vehicles::SEAT_COMMANDER) ? v.turretYaw : 0.0f));
    camera.Pitch = 0.0f;
    vehicleThrottleInput_ = 0.0f;
    vehicleSteerInput_ = 0.0f;
    vehicleDriverLookYaw_ = 0.0f;
    vehicleDriverLookPitch_ = 0.0f;
    vehicleAuxLookYaw_ = role == vehicles::SEAT_COMMANDER ? v.turretYaw : 0.0f;
    vehicleAuxLookPitch_ = 0.0f;
    vehicleCamYawPrev_ = camera.Yaw;
    vehicleCamPitchPrev_ = camera.Pitch;
    for (bool& held : vehicleAmmoKeyHeld_) held = false;
    for (bool& held : vehicleWeaponSlotHeld_) held = false;
    vehiclePassengerFireHeld_ = false;
    vehiclePassengerReloadHeld_ = false;
    vehicleCommanderFireHeld_ = false;
    vehicleCupolaPressed_ = true; // C edge starts clean when entering the seat
    if (role == vehicles::SEAT_PASSENGER) ensurePassengerWeaponAllowed();
    renderer.markCameraCut();
    vehicleToast_ = "ENTERED " + std::string(sp.displayName);
    vehicleToastTimer_ = 2.0f;
    inp.gameplayPickupPressed = true;
    std::cout << "[vehicles] entered " << sp.id << " as "
              << vehicles::seatName(v.type, vehicleSeat_) << std::endl;
    return true;
}

void Game::exitVehicle() {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return;
    vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::Spec& sp = vehicles::spec(v.type);

    glm::vec3 exitFeet = v.position;
    bool placed = false;
    const glm::vec3 exitCandidates[4] = {
        { sp.halfWidth + 1.35f, 0.25f, 0.0f},
        {-sp.halfWidth - 1.35f, 0.25f, 0.0f},
        {0.0f, 0.25f,  sp.halfLength + 1.35f},
        {0.0f, 0.25f, -sp.halfLength - 1.35f}
    };
    for (const glm::vec3& local : exitCandidates) {
        glm::vec3 candidate = vehicles::localToWorld(v.position, v.yaw, local);
        if (placeAtSafePosition(candidate)) {
            exitFeet = candidate;
            placed = true;
            break;
        }
    }
    if (!placed) {
        glm::vec3 candidate = v.position + glm::vec3(0.0f, 1.0f, 0.0f);
        placeAtSafePosition(candidate);
        exitFeet = candidate;
    }
    playerPos = exitFeet;
    playerVelocity = glm::vec3(0.0f);
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;
    camera.Zoom = kDefaultFov;
    camera.Position = playerPos + glm::vec3(0.0f, eyeHeight, 0.0f);
    camera.updateCameraVectors();
    v.speed = 0.0f;
    v.steer = 0.0f;
    activeVehicle_ = -1;
    vehicleSeat_ = 0;
    vehicleThrottleInput_ = 0.0f;
    vehicleSteerInput_ = 0.0f;
    vehicleAuxLookYaw_ = 0.0f;
    vehicleAuxLookPitch_ = 0.0f;
    vehiclePassengerFireHeld_ = false;
    vehiclePassengerReloadHeld_ = false;
    vehicleCommanderFireHeld_ = false;
    renderer.markCameraCut();
    vehicleToast_ = "EXITED " + std::string(sp.displayName);
    vehicleToastTimer_ = 1.5f;
    inp.gameplayPickupPressed = true;
}

void Game::switchVehicleSeat() {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return;
    vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::Spec& sp = vehicles::spec(v.type);
    const int count = std::max(1, vehicles::seatCount(v.type));
    if (count <= 1) return;
    vehicleSeat_ = (vehicleSeat_ + 1) % count;
    const vehicles::SeatRole role = vehicles::seatRole(v.type, vehicleSeat_);
    camera.Yaw = vehicles::wrapDegrees(
        v.yaw + ((role == vehicles::SEAT_GUNNER ||
                  role == vehicles::SEAT_COMMANDER) ? v.turretYaw : 0.0f));
    camera.Pitch = 0.0f;
    camera.Zoom = role == vehicles::SEAT_DRIVER ? 68.0f
               : (role == vehicles::SEAT_GUNNER ? 55.0f : 65.0f);
    vehicleThrottleInput_ = 0.0f;
    vehicleSteerInput_ = 0.0f;
    vehicleDriverLookYaw_ = 0.0f;
    vehicleDriverLookPitch_ = 0.0f;
    vehicleAuxLookYaw_ = role == vehicles::SEAT_COMMANDER ? v.turretYaw : 0.0f;
    vehicleAuxLookPitch_ = 0.0f;
    vehicleCamYawPrev_ = camera.Yaw;
    vehicleCamPitchPrev_ = camera.Pitch;
    for (bool& held : vehicleAmmoKeyHeld_) held = false;
    for (bool& held : vehicleWeaponSlotHeld_) held = false;
    vehiclePassengerFireHeld_ = false;
    vehiclePassengerReloadHeld_ = false;
    vehicleCommanderFireHeld_ = false;
    vehicleCupolaPressed_ = true;
    if (role == vehicles::SEAT_PASSENGER) ensurePassengerWeaponAllowed();
    renderer.markCameraCut();
    vehicleToast_ = std::string("SEAT: ") +
                    vehicles::seatName(v.type, vehicleSeat_) +
                    " - " + sp.displayName;
    vehicleToastTimer_ = 1.8f;
}

void Game::upgradeNearbyVehicle() {
    int index = activeVehicle_;
    if (index < 0) index = nearestVehicleIndex(3.5f);
    if (index < 0 || index >= vehicleCount_) return;
    vehicles::Vehicle& v = vehicleList_[index];
    if (!v.active || !vehicles::isFSeries(v.type)) {
        vehicleToast_ = "THIS VEHICLE HAS NO VARIATIONS";
        vehicleToastTimer_ = 1.6f;
        return;
    }
    const vehicles::Type next = vehicles::nextVariation(v.type);
    if (next == v.type) {
        vehicleToast_ = "ALREADY TOP VARIANT";
        vehicleToastTimer_ = 1.6f;
        return;
    }
    const int modelIndex = static_cast<int>(next);
    if (!vehicleModels_[modelIndex]) return;
    v.type = next;
    v.turretYaw = 0.0f;
    v.fireCooldown = 0.0f;
    v.ammoIndex = 0;
    v.resetModules();
    vehicleInstances_[index].init(vehicleModels_[modelIndex].get());
    if (activeVehicle_ == index) {
        vehicleSeat_ = std::min(vehicleSeat_,
                                vehicles::seatCount(v.type) - 1);
        const vehicles::SeatRole role = vehicles::seatRole(v.type, vehicleSeat_);
        vehicleAuxLookYaw_ = role == vehicles::SEAT_COMMANDER ? v.turretYaw : 0.0f;
        vehicleAuxLookPitch_ = 0.0f;
        if (role == vehicles::SEAT_PASSENGER) ensurePassengerWeaponAllowed();
    }
    const vehicles::Spec& sp = vehicles::spec(next);
    vehicleToast_ = std::string("UPGRADED TO ") + sp.displayName;
    vehicleToastTimer_ = 2.2f;
    playUiSound("ui_select");
    std::cout << "[vehicles] upgraded to " << sp.id << std::endl;
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

bool Game::processVehicleInput(float deltaTime) {
    if (!vehiclesAvailable()) {
        if (activeVehicle_ >= 0) {
            clearVehicleOccupancy();
            camera.Zoom = kDefaultFov;
        }
        return false;
    }

    if (activeDeployedRifle_ >= 0) {
        return processDeployedRifleInput(deltaTime);
    }

    const bool interactDown =
        debugKeyDownForTest(keyBindings.pickup) ||
        debugKeyDownForTest(keyBindings.use);
    const bool seatDown = debugKeyDownForTest(GLFW_KEY_Q);
    const bool upgradeDown = debugKeyDownForTest(GLFW_KEY_F);

    if (activeVehicle_ >= 0 && activeVehicle_ < vehicleCount_) {
        vehicles::Vehicle& v = vehicleList_[activeVehicle_];
        const vehicles::Spec& sp = vehicles::spec(v.type);
        const vehicles::SeatRole role = vehicles::seatRole(v.type, vehicleSeat_);
        const bool canUseGun = role == vehicles::SEAT_GUNNER ||
                               (role == vehicles::SEAT_DRIVER &&
                                sp.driverCanFireGun);
        if (interactDown && !vehicleInteractPressed_) {
            vehicleInteractPressed_ = true;
            exitVehicle();
            return true;
        }
        if (!interactDown) vehicleInteractPressed_ = false;

        if (seatDown && !vehicleSeatPressed_) {
            vehicleSeatPressed_ = true;
            switchVehicleSeat();
        } else if (!seatDown) {
            vehicleSeatPressed_ = false;
        }

        if (upgradeDown && !vehicleUpgradePressed_) {
            vehicleUpgradePressed_ = true;
            upgradeNearbyVehicle();
        } else if (!upgradeDown) {
            vehicleUpgradePressed_ = false;
        }

        const int scroll = pendingWeaponScroll_;
        pendingWeaponScroll_ = 0;
        const bool shootDown = bindingDown(gameSettings_.bindShoot);

        // Gunner / armed driver: vehicle gun ammunition selection.
        if (canUseGun) {
            const int ammoCount = vehicles::ammoOptionCount(v.type);
            int newAmmo = v.ammoIndex;
            if (scroll != 0 && ammoCount > 1) {
                const int dir = scroll > 0 ? 1 : -1;
                newAmmo = (newAmmo + dir + ammoCount) % ammoCount;
            }
            for (int key = 0; key < 4; ++key) {
                const bool down = debugKeyDownForTest(GLFW_KEY_1 + key);
                if (down && !vehicleAmmoKeyHeld_[key]) {
                    if (key < ammoCount) newAmmo = key;
                }
                vehicleAmmoKeyHeld_[key] = down;
            }
            if (newAmmo != v.ammoIndex) {
                v.ammoIndex = newAmmo;
                vehicleToast_ = std::string("AMMO: ") +
                                vehicles::ammoOption(v.type, v.ammoIndex).label;
                vehicleToastTimer_ = 1.8f;
                playUiSound("ui_select");
            }
        }
        for (bool& held : vehicleWeaponSlotHeld_) {
            if (role != vehicles::SEAT_PASSENGER) held = false;
        }

        vehicleThrottleInput_ = 0.0f;
        vehicleSteerInput_ = 0.0f;

        if (role == vehicles::SEAT_DRIVER) {
            float throttle = 0.0f;
            if (debugKeyDownForTest(keyBindings.forward)) throttle += 1.0f;
            if (debugKeyDownForTest(keyBindings.backward)) throttle -= 1.0f;
            float steer = 0.0f;
            if (debugKeyDownForTest(keyBindings.left)) steer += 1.0f;
            if (debugKeyDownForTest(keyBindings.right)) steer -= 1.0f;
            if (debugKeyDownForTest(keyBindings.jump)) {
                // Space is the handbrake while driving.
                throttle = 0.0f;
                v.speed *= std::max(0.0f, 1.0f - 10.0f * deltaTime);
            }
            vehicleThrottleInput_ = throttle;
            vehicleSteerInput_ = steer;
            if (sp.driverCanFireGun && shootDown) fireVehicleWeapon();
        } else if (role == vehicles::SEAT_GUNNER) {
            if (shootDown) fireVehicleWeapon();
        } else if (role == vehicles::SEAT_COMMANDER) {
            const bool cupolaDown = debugKeyDownForTest(GLFW_KEY_C);
            if (cupolaDown && !vehicleCupolaPressed_) {
                v.cupolaOpen = !v.cupolaOpen;
                vehicleToast_ = v.cupolaOpen
                    ? "CUPOLA OPEN - COMMANDER MG READY"
                    : "CUPOLA CLOSED - BUTTONED UP";
                vehicleToastTimer_ = 1.8f;
                playUiSound("ui_select");
            }
            vehicleCupolaPressed_ = cupolaDown;
            if (shootDown) {
                if (v.cupolaOpen) {
                    fireCommanderMg();
                } else if (!vehicleCommanderFireHeld_) {
                    vehicleToast_ = "OPEN CUPOLA WITH C TO FIRE";
                    vehicleToastTimer_ = 1.4f;
                }
                vehicleCommanderFireHeld_ = true;
            } else {
                vehicleCommanderFireHeld_ = false;
            }
        } else { // SEAT_PASSENGER
            for (int slot = 0; slot < 5; ++slot) {
                const bool down = debugKeyDownForTest(keyBindings.weaponSlot[slot]);
                if (down && !vehicleWeaponSlotHeld_[slot]) {
                    if (slot == 1) selectWeaponSlot(1);          // sidearm
                    else if (slot == 3 || slot == 4) selectWeaponSlot(slot); // grenades
                }
                vehicleWeaponSlotHeld_[slot] = down;
            }
            if (scroll != 0) cyclePassengerWeapon(scroll > 0 ? 1 : -1);

            const bool reloadDown = debugKeyDownForTest(GLFW_KEY_R);
            if (reloadDown && !vehiclePassengerReloadHeld_) {
                if (currentWeaponInstance) currentWeaponInstance->reload();
            }
            vehiclePassengerReloadHeld_ = reloadDown;

            const bool allowed =
                currentWeapon == PISTOL || currentWeapon == PRO_PISTOL ||
                currentWeapon == GRENADE || currentWeapon == FLASHBANG ||
                currentWeapon == SMOKE_GRENADE;
            const bool semi = currentWeapon == PRO_PISTOL;
            const bool triggered = shootDown && (!semi || !vehiclePassengerFireHeld_);
            vehiclePassengerFireHeld_ = shootDown;
            if (triggered && allowed) firePassengerWeapon();
        }
        return true;
    }

    // On foot: E uses a deployed rifle or enters the nearest vehicle; F
    // upgrades an F-series or detaches a Vespa's M20 rifle.
    if (interactDown && !vehicleInteractPressed_) {
        vehicleInteractPressed_ = true;
        const int nearRifle = nearestDeployedRifle(2.4f);
        if (nearRifle >= 0 && enterDeployedRifle(nearRifle)) return true;
        const int near = nearestVehicleIndex(2.6f);
        if (near >= 0 && enterVehicle(near, 0)) return true;
    } else if (!interactDown) {
        vehicleInteractPressed_ = false;
    }
    if (upgradeDown && !vehicleUpgradePressed_) {
        vehicleUpgradePressed_ = true;
        const int near = nearestVehicleIndex(3.5f);
        if (near >= 0) {
            const vehicles::Vehicle& nearV = vehicleList_[near];
            if (nearV.type == vehicles::VESPA_150_TAP &&
                nearV.rifleAttached && nearV.active && !nearV.destroyed) {
                deployRifleFromVehicle(near);
            } else {
                upgradeNearbyVehicle();
            }
        }
    } else if (!upgradeDown) {
        vehicleUpgradePressed_ = false;
    }
    vehicleSeatPressed_ = seatDown;
    return false;
}

// ---------------------------------------------------------------------------
// Physics / update
// ---------------------------------------------------------------------------

bool Game::vehiclePlacementBlocked(const glm::vec3& pos, float yaw,
                                   const vehicles::Spec& sp) const {
    if (!currentMap) return false;
    const float yawRad = glm::radians(yaw);
    const float c = std::abs(std::cos(yawRad));
    const float s = std::abs(std::sin(yawRad));
    const float hx = sp.halfWidth * c + sp.halfLength * s;
    const float hz = sp.halfWidth * s + sp.halfLength * c;
    const glm::vec3 mn(pos.x - hx, pos.y + 0.25f, pos.z - hz);
    const glm::vec3 mx(pos.x + hx, pos.y + sp.height, pos.z + hz);
    if (currentMap->boxOverlapsBlock(mn, mx)) return true;
    const glm::vec3 half = currentMap->getDimensions() * 0.5f;
    if (pos.x - hx < -half.x + 0.5f || pos.x + hx > half.x - 0.5f) return true;
    if (pos.z - hz < -half.z + 0.5f || pos.z + hz > half.z - 0.5f) return true;
    return false;
}

void Game::updatePlayerVehicle(float deltaTime) {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return;
    vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::Spec& sp = vehicles::spec(v.type);

    if (v.fireCooldown > 0.0f) {
        v.fireCooldown = std::max(0.0f, v.fireCooldown - deltaTime);
    }
    if (v.commanderMgCooldown > 0.0f) {
        v.commanderMgCooldown = std::max(0.0f, v.commanderMgCooldown - deltaTime);
    }
    if (v.recoilKick > 0.0f) {
        v.recoilKick = std::max(0.0f, v.recoilKick - deltaTime / 0.36f);
    }
    if (vehicleToastTimer_ > 0.0f) {
        vehicleToastTimer_ = std::max(0.0f, vehicleToastTimer_ - deltaTime);
    }

    if (v.destroyed) {
        playerPos = v.position;
        playerVelocity = glm::vec3(0.0f);
        return;
    }

    // Destroyed modules reduce or remove mobility.
    const bool engineDead = v.modules[vehicles::MODULE_ENGINE].destroyed;
    const bool transmissionDead = v.modules[vehicles::MODULE_TRANSMISSION].destroyed;
    const bool driverDead = v.modules[vehicles::MODULE_DRIVER].destroyed;
    const bool leftTrackDead = v.modules[vehicles::MODULE_TRACK_LEFT].destroyed;
    const bool rightTrackDead = v.modules[vehicles::MODULE_TRACK_RIGHT].destroyed;
    const bool bothTracksDead = leftTrackDead && rightTrackDead;
    float speedScale = 1.0f;
    float turnScale = 1.0f;
    if (leftTrackDead || rightTrackDead) {
        speedScale *= 0.55f;
        turnScale *= 0.55f;
    }
    if (bothTracksDead) speedScale = 0.0f;

    // Driver / coasting physics.
    const vehicles::SeatRole role = vehicles::seatRole(v.type, vehicleSeat_);
    float throttle = role == vehicles::SEAT_DRIVER ? vehicleThrottleInput_ : 0.0f;
    float steerInput = role == vehicles::SEAT_DRIVER ? vehicleSteerInput_ : 0.0f;
    if (engineDead || transmissionDead || driverDead || bothTracksDead) {
        throttle = 0.0f;
    }
    if (driverDead || bothTracksDead) steerInput = 0.0f;
    if (throttle > 0.01f) {
        if (v.speed < 0.0f) {
            v.speed = std::min(0.0f, v.speed + sp.brakeDeceleration * deltaTime);
        } else {
            v.speed += sp.acceleration * deltaTime;
        }
    } else if (throttle < -0.01f) {
        if (v.speed > 0.0f) {
            v.speed = std::max(0.0f, v.speed - sp.brakeDeceleration * deltaTime);
        } else {
            v.speed -= sp.acceleration * 0.8f * deltaTime;
        }
    } else {
        const float drop = (sp.rollingDrag + 0.25f) * deltaTime;
        if (v.speed > 0.0f) v.speed = std::max(0.0f, v.speed - drop);
        else if (v.speed < 0.0f) v.speed = std::min(0.0f, v.speed + drop);
    }
    v.speed = glm::clamp(v.speed, -sp.maxReverseSpeed * speedScale,
                         sp.maxForwardSpeed * speedScale);
    if (engineDead || transmissionDead) {
        const float stop = (sp.brakeDeceleration * 0.55f) * deltaTime;
        if (v.speed > 0.0f) v.speed = std::max(0.0f, v.speed - stop);
        else if (v.speed < 0.0f) v.speed = std::min(0.0f, v.speed + stop);
    }

    const float steerBlend = 1.0f - std::exp(-6.0f * deltaTime);
    v.steer += (steerInput - v.steer) * steerBlend;
    if (std::abs(v.steer) < 0.005f) v.steer = 0.0f;

    // Enlisted-style steering: the hull turns while the vehicle is rolling.
    const float speedAbs = std::abs(v.speed);
    const float turnFactor = glm::clamp(speedAbs / sp.minTurnSpeed, 0.0f, 1.0f);
    if (turnFactor > 0.001f && std::abs(v.steer) > 0.001f) {
        const float direction = v.speed >= 0.0f ? 1.0f : -1.0f;
        v.yaw -= v.steer * sp.turnRateDeg * turnScale * turnFactor * direction * deltaTime;
        v.yaw = vehicles::wrapDegrees(v.yaw);
    }

    if (speedAbs > 0.001f) {
        const glm::vec3 forward = vehicles::forwardDir(v.yaw);
        const glm::vec3 step = forward * v.speed * deltaTime;
        glm::vec3 candidate = v.position + step;
        if (vehiclePlacementBlocked(candidate, v.yaw, sp)) {
            // Try sliding along one axis, then stop if fully blocked.
            glm::vec3 slideX = v.position + glm::vec3(step.x, 0.0f, 0.0f);
            glm::vec3 slideZ = v.position + glm::vec3(0.0f, 0.0f, step.z);
            if (!vehiclePlacementBlocked(slideX, v.yaw, sp)) {
                candidate = slideX;
            } else if (!vehiclePlacementBlocked(slideZ, v.yaw, sp)) {
                candidate = slideZ;
            } else {
                candidate = v.position;
                v.speed *= -0.12f;
            }
        }
        v.position = candidate;
        float floorY = v.position.y;
        if (currentMap &&
            currentMap->getFloorBelow(v.position + glm::vec3(0.0f, 0.8f, 0.0f),
                                      std::min(sp.halfWidth, 1.0f), 5.0f, floorY)) {
            v.position.y = floorY + 0.02f;
        }
    }

    v.wheelSpin += v.speed * deltaTime / std::max(0.1f, sp.wheelRadius);
    const float twoPi = 6.28318530718f;
    v.wheelSpin = std::fmod(v.wheelSpin, twoPi);

    // Crush enemies/bots caught under a moving vehicle.
    applyVehicleRunOver(v, sp);

    // Keep the player's logical feet at the vehicle so bots/targeting follow.
    playerPos = v.position;
    playerVelocity = glm::vec3(0.0f);
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;

    // Camera per seat.  Driver/commander/passenger look around relative to
    // the hull (so vehicle turns carry the view), the gunner aims the turret.
    glm::vec3 eyeLocal;
    if (role == vehicles::SEAT_DRIVER) {
        eyeLocal = sp.driverEye;
    } else if (role == vehicles::SEAT_GUNNER) {
        eyeLocal = sp.gunnerEye;
    } else if (role == vehicles::SEAT_COMMANDER) {
        const glm::vec3 baseEye = v.cupolaOpen ? sp.commanderEyeOpen
                                               : sp.commanderEyeClosed;
        eyeLocal = rotateAroundTurret(sp, v.turretYaw, baseEye);
    } else {
        eyeLocal = vehicles::seatEye(v.type, sp, vehicleSeat_, false);
    }
    camera.Position = vehicles::localToWorld(v.position, v.yaw, eyeLocal);

    const float lookYawMin = role == vehicles::SEAT_DRIVER ? -120.0f : -150.0f;
    const float lookYawMax = role == vehicles::SEAT_DRIVER ?  120.0f :  150.0f;
    const float lookPitchMin = -35.0f;
    const float lookPitchMax = role == vehicles::SEAT_DRIVER ? 30.0f : 35.0f;

    if (role == vehicles::SEAT_GUNNER) {
        camera.Pitch = glm::clamp(camera.Pitch, -35.0f, 25.0f);
        const bool opticsDead = v.modules[vehicles::MODULE_OPTICS].destroyed;
        const bool ringDead = v.modules[vehicles::MODULE_TURRET_RING].destroyed;
        const bool sight = (v.type == vehicles::F_IC || v.type == vehicles::F_UC ||
                            v.type == vehicles::F_AT || v.type == vehicles::CENTAURO_2);
        camera.Zoom = opticsDead ? 68.0f : (sight ? 30.0f : 55.0f);
        if (!ringDead) {
            v.turretYaw = vehicles::wrapDegrees(camera.Yaw - v.yaw);
        } else if (opticsDead) {
            camera.Yaw = vehicles::wrapDegrees(v.yaw + v.turretYaw);
        }
        vehicleCamYawPrev_ = camera.Yaw;
        vehicleCamPitchPrev_ = camera.Pitch;
    } else {
        // Driver, commander and passengers keep a hull-relative look angle.
        const float dyaw = vehicles::wrapDegrees(camera.Yaw - vehicleCamYawPrev_);
        const float dpitch = camera.Pitch - vehicleCamPitchPrev_;
        if (role == vehicles::SEAT_DRIVER) {
            if (sp.driverCanFireGun && !sp.hasTurretNode) {
                // Fixed gun: the driver cannot free-aim horizontally; the
                // scooter itself is aimed by steering.
                vehicleDriverLookYaw_ = 0.0f;
                vehicleDriverLookPitch_ = 0.0f;
            } else {
                vehicleDriverLookYaw_ = glm::clamp(vehicleDriverLookYaw_ + dyaw,
                                                   lookYawMin, lookYawMax);
                vehicleDriverLookPitch_ = glm::clamp(vehicleDriverLookPitch_ + dpitch,
                                                     lookPitchMin, lookPitchMax);
            }
            const float kickPitch = sp.gunRecoilPitchDeg * v.recoilKick;
            const float kickYaw = sp.gunRecoilYawDeg * v.recoilYawDir * v.recoilKick;
            camera.Yaw = vehicles::wrapDegrees(
                v.yaw + vehicleDriverLookYaw_ + kickYaw);
            camera.Pitch = glm::clamp(vehicleDriverLookPitch_ + kickPitch,
                                      -35.0f, 45.0f);
            camera.Zoom = 68.0f;
        } else {
            vehicleAuxLookYaw_ = glm::clamp(vehicleAuxLookYaw_ + dyaw,
                                            lookYawMin, lookYawMax);
            vehicleAuxLookPitch_ = glm::clamp(vehicleAuxLookPitch_ + dpitch,
                                              lookPitchMin, lookPitchMax);
            camera.Yaw = vehicles::wrapDegrees(v.yaw + vehicleAuxLookYaw_);
            camera.Pitch = vehicleAuxLookPitch_;
            camera.Zoom = role == vehicles::SEAT_COMMANDER
                              ? (v.cupolaOpen ? 65.0f : 45.0f)
                              : 68.0f;
        }
        if (role == vehicles::SEAT_COMMANDER) {
            const float relAim = vehicles::wrapDegrees(
                camera.Yaw - v.yaw - v.turretYaw);
            v.commanderMgYaw = std::clamp(relAim, -kCommanderMgMaxYaw,
                                          kCommanderMgMaxYaw);
        }
        vehicleCamYawPrev_ = camera.Yaw;
        vehicleCamPitchPrev_ = camera.Pitch;
    }
    camera.updateCameraVectors();
}

vehicles::SeatRole Game::currentVehicleSeatRole() const {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_)
        return vehicles::SEAT_DRIVER;
    return vehicles::seatRole(vehicleList_[activeVehicle_].type, vehicleSeat_);
}

glm::vec3 Game::rotateAroundTurret(const vehicles::Spec& spec, float turretYaw,
                                   const glm::vec3& point) const {
    const glm::quat q = glm::angleAxis(glm::radians(-turretYaw),
                                       glm::vec3(0.0f, 1.0f, 0.0f));
    return spec.turretPivot +
           glm::vec3(q * glm::vec4(point - spec.turretPivot, 0.0f));
}

glm::vec3 Game::computeVehicleAimPoint(const glm::vec3& origin,
                                       const glm::vec3& forward,
                                       float maxDistance) const {
    glm::vec3 dir = forward;
    if (glm::length(dir) < 1e-5f) dir = glm::vec3(1.0f, 0.0f, 0.0f);
    dir = glm::normalize(dir);
    float distance = std::max(1.0f, maxDistance);
    if (currentMap) {
        for (const MapBlock& block : currentMap->getCollisionBlocks()) {
            if (!block.solid) continue;
            const MapBlockRayHit hit =
                intersectMapBlockRay(block, origin, dir, distance);
            if (hit.hit && hit.distance > 0.25f && hit.distance < distance) {
                distance = hit.distance;
            }
        }
    }
    auto considerTarget = [&](const glm::vec3& center, float radius) {
        const glm::vec3 oc = center - origin;
        const float along = glm::dot(oc, dir);
        if (along <= 0.5f) return;
        const float perp2 = glm::dot(oc, oc) - along * along;
        if (perp2 > radius * radius) return;
        const float entry = along - std::sqrt(std::max(0.0f, radius * radius - perp2));
        if (entry > 0.25f && entry < distance) distance = entry;
    };
    for (const Enemy& enemy : enemies) {
        if (!enemy.active || !enemy.alive) continue;
        considerTarget(glm::vec3(enemy.x, enemy.y + 1.0f, enemy.z), 0.65f);
    }
    for (const RemotePlayer& remote : remotePlayers) {
        if (!remote.active || remote.isDead) continue;
        considerTarget(remote.position + glm::vec3(0.0f, 1.0f, 0.0f), 0.65f);
    }
    return origin + dir * distance;
}

glm::vec3 Game::commanderMgMuzzleWorld(const vehicles::Vehicle& v,
                                       const vehicles::Spec& sp) const {
    const glm::quat qTurret = glm::angleAxis(glm::radians(-v.turretYaw),
                                             glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::quat qMg = glm::angleAxis(glm::radians(-v.commanderMgYaw),
                                         glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 relMg = glm::vec3(
        qMg * glm::vec4(sp.commanderMgMuzzle - sp.commanderMgPivot, 0.0f));
    const glm::vec3 inTurret = sp.commanderMgPivot + relMg;
    const glm::vec3 local = sp.turretPivot + glm::vec3(
        qTurret * glm::vec4(inTurret - sp.turretPivot, 0.0f));
    return vehicles::localToWorld(v.position, v.yaw, local);
}

bool Game::vehicleCurrentSeatCanAim() const {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return false;
    const vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::Spec& sp = vehicles::spec(v.type);
    const vehicles::SeatRole role = vehicles::seatRole(v.type, vehicleSeat_);
    if (role == vehicles::SEAT_GUNNER) {
        return vehicles::ammoOptionCount(v.type) > 0;
    }
    if (role == vehicles::SEAT_COMMANDER) {
        return sp.hasCupolaMg && v.cupolaOpen;
    }
    if (role == vehicles::SEAT_DRIVER) {
        return sp.driverCanFireGun && v.rifleAttached &&
               vehicles::ammoOptionCount(v.type) > 0;
    }
    return role == vehicles::SEAT_PASSENGER;
}

void Game::ensurePassengerWeaponAllowed() {
    const bool allowed =
        currentWeapon == PISTOL || currentWeapon == PRO_PISTOL ||
        currentWeapon == GRENADE || currentWeapon == FLASHBANG ||
        currentWeapon == SMOKE_GRENADE;
    if (!allowed) {
        switchWeapon(hasProPistol_ ? PRO_PISTOL : PISTOL);
    }
}

void Game::cyclePassengerWeapon(int direction) {
    WeaponType list[4];
    int count = 0;
    list[count++] = hasProPistol_ ? PRO_PISTOL : PISTOL;
    if (hasHEGrenade_) list[count++] = GRENADE;
    if (hasFlashbang_) list[count++] = FLASHBANG;
    if (hasSmokeGrenade_) list[count++] = SMOKE_GRENADE;
    if (count <= 1) return;
    int current = 0;
    for (int i = 0; i < count; ++i) {
        if (list[i] == currentWeapon) { current = i; break; }
    }
    const int step = direction >= 0 ? 1 : -1;
    const int next = ((current + step) % count + count) % count;
    switchWeapon(list[next]);
}

int Game::nearestDeployedRifle(float maxDistance) const {
    if (activeDeployedRifle_ >= 0) return -1;
    int best = -1;
    float bestDist = maxDistance;
    for (int i = 0; i < kMaxDeployedRifles; ++i) {
        const DeployedRifle& r = deployedRifles_[i];
        if (!r.active) continue;
        const float dx = playerPos.x - r.groundPos.x;
        const float dz = playerPos.z - r.groundPos.z;
        const float dist = std::sqrt(dx * dx + dz * dz);
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

bool Game::deployStationaryRifle() {
    if (activeVehicle_ >= 0 || activeDeployedRifle_ >= 0) return false;
    int slot = -1;
    for (int i = 0; i < kMaxDeployedRifles; ++i) {
        if (!deployedRifles_[i].active) { slot = i; break; }
    }
    if (slot < 0) return false;

    const float yaw = glm::radians(camera.Yaw);
    const glm::vec3 fwd(std::cos(yaw), 0.0f, std::sin(yaw));
    const glm::vec3 right(-std::sin(yaw), 0.0f, std::cos(yaw));
    const glm::vec3 offsets[] = {
        fwd * 1.65f, right * 1.45f, -right * 1.45f, -fwd * 1.55f,
        fwd * 1.1f + right * 1.2f, fwd * 1.1f - right * 1.2f
    };
    for (const glm::vec3& off : offsets) {
        glm::vec3 candidate = playerPos + off;
        candidate.y = playerPos.y;
        float floorY = candidate.y;
        if (currentMap) {
            if (!currentMap->getFloorBelow(candidate + glm::vec3(0.0f, 1.0f, 0.0f),
                                           0.35f, 6.0f, floorY)) {
                continue;
            }
            candidate.y = floorY;
        }
        const glm::vec3 mn(candidate.x - 0.35f, candidate.y + 0.05f,
                           candidate.z - 0.35f);
        const glm::vec3 mx(candidate.x + 0.35f, candidate.y + 1.05f,
                           candidate.z + 0.35f);
        if (currentMap && currentMap->boxOverlapsBlock(mn, mx)) continue;
        if (bodyBoxOverlapsVehicle(mn, mx)) continue;

        DeployedRifle& rifle = deployedRifles_[slot];
        rifle = DeployedRifle{};
        rifle.active = true;
        rifle.groundPos = candidate;
        rifle.yaw = vehicles::wrapDegrees(camera.Yaw);
        rifle.pitch = 0.0f;
        vehicleToast_ = "MOUNTED 50CAL PLACED - " +
                        settings::keyName(keyBindings.pickup) + " TO USE";
        vehicleToastTimer_ = 2.0f;
        playUiSound("ui_select");
        return true;
    }
    vehicleToast_ = "NO SPACE TO PLACE MOUNTED 50CAL";
    vehicleToastTimer_ = 1.6f;
    return false;
}

bool Game::deployRifleFromVehicle(int vehicleIndex) {
    if (vehicleIndex < 0 || vehicleIndex >= vehicleCount_) return false;
    if (activeVehicle_ >= 0 || activeDeployedRifle_ >= 0) return false;
    vehicles::Vehicle& v = vehicleList_[vehicleIndex];
    if (!v.active || v.destroyed || vehicleHasRemoteOccupant(v) ||
        v.type != vehicles::VESPA_150_TAP || !v.rifleAttached) {
        return false;
    }
    int slot = -1;
    for (int i = 0; i < kMaxDeployedRifles; ++i) {
        if (!deployedRifles_[i].active) { slot = i; break; }
    }
    if (slot < 0) return false;

    const float yaw = glm::radians(camera.Yaw);
    const glm::vec3 fwd(std::cos(yaw), 0.0f, std::sin(yaw));
    const glm::vec3 right(-std::sin(yaw), 0.0f, std::cos(yaw));
    const glm::vec3 offsets[] = {
        fwd * 1.65f, right * 1.45f, -right * 1.45f, -fwd * 1.55f,
        fwd * 1.1f + right * 1.2f, fwd * 1.1f - right * 1.2f
    };
    for (const glm::vec3& off : offsets) {
        glm::vec3 candidate = playerPos + off;
        candidate.y = playerPos.y;
        float floorY = candidate.y;
        if (currentMap) {
            if (!currentMap->getFloorBelow(candidate + glm::vec3(0.0f, 1.0f, 0.0f),
                                           0.35f, 6.0f, floorY)) {
                continue;
            }
            candidate.y = floorY;
        }
        const glm::vec3 mn(candidate.x - 0.35f, candidate.y + 0.05f,
                           candidate.z - 0.35f);
        const glm::vec3 mx(candidate.x + 0.35f, candidate.y + 1.05f,
                           candidate.z + 0.35f);
        if (currentMap && currentMap->boxOverlapsBlock(mn, mx)) continue;
        if (bodyBoxOverlapsVehicle(mn, mx)) continue;

        DeployedRifle& rifle = deployedRifles_[slot];
        rifle = DeployedRifle{};
        rifle.active = true;
        rifle.groundPos = candidate;
        rifle.yaw = vehicles::wrapDegrees(camera.Yaw);
        rifle.pitch = 0.0f;
        v.rifleAttached = false;
        vehicleToast_ = "M20 RIFLE DEPLOYED - " +
                        settings::keyName(keyBindings.pickup) + " TO USE";
        vehicleToastTimer_ = 2.0f;
        playUiSound("ui_select");
        std::cout << "[vehicles] detached M20 rifle from " << vehicles::spec(v.type).id
                  << std::endl;
        return true;
    }
    vehicleToast_ = "NO SPACE TO PLACE M20 RIFLE";
    vehicleToastTimer_ = 1.6f;
    return false;
}

bool Game::enterDeployedRifle(int index) {
    if (index < 0 || index >= kMaxDeployedRifles) return false;
    DeployedRifle& r = deployedRifles_[index];
    if (!r.active || activeVehicle_ >= 0 || activeDeployedRifle_ >= 0) return false;
    activeDeployedRifle_ = index;
    r.recoilKick = 0.0f;
    deployedAimYaw_ = r.yaw;
    deployedAimPitch_ = std::clamp(r.pitch, -15.0f, 35.0f);
    playerVelocity = glm::vec3(0.0f);
    isJumping = false;
    inp.jumpHeld = false;
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;
    sniperScoped_ = false;
    playerPos = r.groundPos;
    camera.Yaw = vehicles::wrapDegrees(deployedAimYaw_);
    camera.Pitch = deployedAimPitch_;
    camera.Zoom = 60.0f;
    camera.Position = r.groundPos + glm::vec3(0.0f, kM20MountHeight + 0.12f, 0.0f);
    camera.updateCameraVectors();
    deployedPrevCamYaw_ = camera.Yaw;
    deployedPrevCamPitch_ = camera.Pitch;
    for (bool& held : vehicleAmmoKeyHeld_) held = false;
    pendingWeaponScroll_ = 0;
    vehicleInteractPressed_ = true;
    vehicleToast_ = "USING M20 RIFLE - " +
                    settings::keyName(keyBindings.pickup) + " TO LEAVE";
    vehicleToastTimer_ = 1.8f;
    renderer.markCameraCut();
    return true;
}

void Game::exitDeployedRifle() {
    if (activeDeployedRifle_ < 0 || activeDeployedRifle_ >= kMaxDeployedRifles) return;
    DeployedRifle& r = deployedRifles_[activeDeployedRifle_];
    r.yaw = deployedAimYaw_;
    r.pitch = deployedAimPitch_;
    r.recoilKick = 0.0f;
    const float yaw = glm::radians(r.yaw);
    const glm::vec3 fwd(std::cos(yaw), 0.0f, std::sin(yaw));
    const glm::vec3 right(-std::sin(yaw), 0.0f, std::cos(yaw));
    glm::vec3 feet = r.groundPos;
    for (const glm::vec3& off : {right * 1.0f, -right * 1.0f,
                                 -fwd * 1.5f, fwd * 1.5f}) {
        glm::vec3 candidate = r.groundPos + off;
        if (placeAtSafePosition(candidate)) { feet = candidate; break; }
    }
    playerPos = feet;
    playerVelocity = glm::vec3(0.0f);
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;
    camera.Yaw = r.yaw;
    camera.Pitch = 0.0f;
    camera.Zoom = kDefaultFov;
    camera.Position = playerPos + glm::vec3(0.0f, eyeHeight, 0.0f);
    camera.updateCameraVectors();
    activeDeployedRifle_ = -1;
    vehicleInteractPressed_ = true;
    vehicleToast_ = "LEFT M20 RIFLE";
    vehicleToastTimer_ = 1.5f;
    inp.gameplayPickupPressed = true;
    renderer.markCameraCut();
}

bool Game::processDeployedRifleInput(float deltaTime) {
    (void)deltaTime;
    if (activeDeployedRifle_ < 0 || activeDeployedRifle_ >= kMaxDeployedRifles)
        return false;
    DeployedRifle& r = deployedRifles_[activeDeployedRifle_];
    if (!r.active) { activeDeployedRifle_ = -1; return false; }
    const bool interactDown =
        debugKeyDownForTest(keyBindings.pickup) ||
        debugKeyDownForTest(keyBindings.use);
    if (interactDown && !vehicleInteractPressed_) {
        vehicleInteractPressed_ = true;
        exitDeployedRifle();
        return true;
    }
    if (!interactDown) vehicleInteractPressed_ = false;

    const int scroll = pendingWeaponScroll_;
    pendingWeaponScroll_ = 0;
    const int ammoCount = vehicles::ammoOptionCount(vehicles::VESPA_150_TAP);
    int newAmmo = r.ammoIndex;
    if (scroll != 0 && ammoCount > 1) {
        const int dir = scroll > 0 ? 1 : -1;
        newAmmo = (newAmmo + dir + ammoCount) % ammoCount;
    }
    for (int key = 0; key < 4; ++key) {
        const bool down = debugKeyDownForTest(GLFW_KEY_1 + key);
        if (down && !vehicleAmmoKeyHeld_[key] && key < ammoCount) newAmmo = key;
        vehicleAmmoKeyHeld_[key] = down;
    }
    if (newAmmo != r.ammoIndex) {
        r.ammoIndex = newAmmo;
        vehicleToast_ = std::string("AMMO: ") +
            vehicles::ammoOption(vehicles::VESPA_150_TAP, r.ammoIndex).label;
        vehicleToastTimer_ = 1.8f;
        playUiSound("ui_select");
    }
    if (bindingDown(gameSettings_.bindShoot)) fireDeployedRifle();
    return true;
}

void Game::updateDeployedRifle(float deltaTime) {
    if (activeDeployedRifle_ < 0 || activeDeployedRifle_ >= kMaxDeployedRifles)
        return;
    DeployedRifle& r = deployedRifles_[activeDeployedRifle_];
    if (!r.active) { activeDeployedRifle_ = -1; return; }
    if (r.cooldown > 0.0f) r.cooldown = std::max(0.0f, r.cooldown - deltaTime);
    if (r.recoilKick > 0.0f) {
        r.recoilKick = std::max(0.0f, r.recoilKick - deltaTime / 0.36f);
    }
    const vehicles::Spec& sp = vehicles::spec(vehicles::VESPA_150_TAP);
    const float dyaw = vehicles::wrapDegrees(camera.Yaw - deployedPrevCamYaw_);
    const float dpitch = camera.Pitch - deployedPrevCamPitch_;
    deployedAimYaw_ = vehicles::wrapDegrees(deployedAimYaw_ + dyaw);
    deployedAimPitch_ = std::clamp(deployedAimPitch_ + dpitch, -15.0f, 35.0f);
    r.yaw = deployedAimYaw_;
    r.pitch = deployedAimPitch_;
    const float kickPitch = sp.gunRecoilPitchDeg * r.recoilKick;
    const float kickYaw = sp.gunRecoilYawDeg * r.recoilYawDir * r.recoilKick;
    camera.Yaw = vehicles::wrapDegrees(deployedAimYaw_ + kickYaw);
    camera.Pitch = glm::clamp(deployedAimPitch_ + kickPitch, -20.0f, 45.0f);
    camera.Zoom = 60.0f;
    camera.updateCameraVectors();
    const glm::vec3 gunCenter = r.groundPos + glm::vec3(0.0f, kM20MountHeight, 0.0f);
    // Position the eye behind the rifle using the clean aim direction, so the
    // recoil kick shakes the view without dragging the camera through the gun.
    const glm::mat4 aim = m20AimTransform(gunCenter, r.yaw, r.pitch);
    const glm::vec3 aimFwd(aim[2]);
    const glm::vec3 aimUp(aim[1]);
    camera.Position = gunCenter - aimFwd * 2.15f + aimUp * 0.22f;
    deployedPrevCamYaw_ = camera.Yaw;
    deployedPrevCamPitch_ = camera.Pitch;
    playerPos = r.groundPos;
    playerVelocity = glm::vec3(0.0f);
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;
}

bool Game::fireDeployedRifle() {
    if (activeDeployedRifle_ < 0 || activeDeployedRifle_ >= kMaxDeployedRifles)
        return false;
    DeployedRifle& r = deployedRifles_[activeDeployedRifle_];
    if (!r.active || r.cooldown > 0.0f) return false;
    const vehicles::Spec& sp = vehicles::spec(vehicles::VESPA_150_TAP);
    const vehicles::AmmoOption& ammoOpt =
        vehicles::ammoOption(vehicles::VESPA_150_TAP, r.ammoIndex);
    r.yaw = deployedAimYaw_;
    r.pitch = deployedAimPitch_;
    const glm::vec3 gunCenter = r.groundPos + glm::vec3(0.0f, kM20MountHeight, 0.0f);
    const glm::mat4 aim = m20AimTransform(gunCenter, r.yaw, r.pitch);
    const glm::vec3 muzzle = glm::vec3(aim * glm::vec4(kM20MuzzleLocal, 1.0f));
    const float maxAimDistance = std::max(60.0f, sp.gunProjectileSpeed *
                                                     sp.gunProjectileLife * 0.8f);
    const glm::vec3 aimPoint =
        computeVehicleAimPoint(camera.Position, camera.Front, maxAimDistance);
    glm::vec3 direction = aimPoint - muzzle;
    if (glm::length(direction) < 1e-4f) direction = camera.Front;
    direction = glm::normalize(direction);
    const bool explosive = ammoIsExplosive(ammoOpt.type);
    const int projectileType = explosive ? 5 : 4;
    const float speed = explosive ? sp.gunProjectileSpeed
                                  : sp.gunProjectileSpeed * 4.0f;
    if (!createProjectile(muzzle, direction * speed, sp.gunProjectileLife,
                          0, projectileType, ammoOpt.type)) {
        return false;
    }
    r.cooldown = sp.gunCooldown;
    r.recoilKick = 1.0f;
    r.recoilYawDir = (static_cast<float>(std::rand()) / RAND_MAX) * 2.0f - 1.0f;
    playSoundEffect("sniper_fire_thunder", muzzle, 0.95f);
    return true;
}

void Game::renderDeployedRifles() {
    if (!currentMap || !m20RifleModel_) return;
    const vehicles::Spec& sp = vehicles::spec(vehicles::VESPA_150_TAP);
    const glm::vec3 standColor(0.18f, 0.20f, 0.18f);
    for (int i = 0; i < kMaxDeployedRifles; ++i) {
        DeployedRifle& r = deployedRifles_[i];
        if (!r.active) continue;
        const glm::vec3 gunCenter =
            r.groundPos + glm::vec3(0.0f, kM20MountHeight, 0.0f);
        const glm::mat4 aim = m20AimTransform(gunCenter, r.yaw, r.pitch);
        const glm::vec3 aimFwd(aim[2]);
        const glm::vec3 visualCenter =
            gunCenter - aimFwd * (sp.gunRecoilTravel * r.recoilKick);
        const glm::mat4 root = m20AimTransform(visualCenter, r.yaw, r.pitch);

        GltfInstance& inst = deployedRifleInstances_[i];
        if (!inst.valid()) inst.init(m20RifleModel_.get());
        if (inst.valid()) {
            inst.clearNodeOverrides();
            inst.setPose(-1, 0.0f, 0.0f);
            inst.update();
            renderer.submitModel(m20RifleModel_.get(), &inst, root,
                                 glm::vec3(1.0f));
        }

        // Simple ground mount under the detached recoilless rifle.
        glm::mat4 base = glm::translate(glm::mat4(1.0f),
            r.groundPos + glm::vec3(0.0f, 0.04f, 0.0f));
        base = glm::scale(base, glm::vec3(0.58f, 0.08f, 0.58f));
        renderer.drawCube(base, standColor);
        glm::mat4 post = glm::translate(glm::mat4(1.0f),
            r.groundPos + glm::vec3(0.0f, 0.43f, 0.0f));
        post = glm::scale(post, glm::vec3(0.16f, 0.86f, 0.16f));
        renderer.drawCube(post, standColor);
    }
}

void Game::applyVehicleRunOver(const vehicles::Vehicle& v,
                               const vehicles::Spec& sp) {
    const float speed = std::abs(v.speed);
    if (speed < 1.0f || v.destroyed) return;
    const float yaw = glm::radians(v.yaw);
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    auto inFootprint = [&](const glm::vec3& feet) {
        const float dx = feet.x - v.position.x;
        const float dz = feet.z - v.position.z;
        const float lx = dx * sy - dz * cy;
        const float lz = dx * cy + dz * sy;
        if (std::abs(lx) > sp.halfWidth + 0.35f) return false;
        if (std::abs(lz) > sp.halfLength + 0.35f) return false;
        return feet.y >= v.position.y - 0.35f &&
               feet.y <= v.position.y + sp.height + 0.2f;
    };
    const float damage = 110.0f + speed * 12.0f;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        Enemy& enemy = enemies[i];
        if (!enemy.active || !enemy.alive) continue;
        const glm::vec3 feet(enemy.x, enemy.y, enemy.z);
        if (!inFootprint(feet)) continue;
        playSoundEffect("hit_flesh", feet + glm::vec3(0.0f, 0.8f, 0.0f), 0.85f);
        std::cout << "[vehicle] ran over enemy with " << sp.id << std::endl;
        applyEnemyDamage(enemy, damage);
    }
    for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) {
        RemotePlayer& remote = remotePlayers[i];
        if (!remote.active || remote.isDead) continue;
        if (remoteIdInVehicle(remote.id)) continue;
        if (!inFootprint(remote.position)) continue;
        if (networkClient && networkClient->isConnected()) {
            const uint16_t packetDamage = static_cast<uint16_t>(
                std::max(1.0f, std::round(damage)));
            networkClient->sendPlayerDamage(remote.id, packetDamage, 0,
                                            static_cast<uint8_t>(ammo::FMJ));
            PvpRemote& book = pvpRemotes_[i];
            book.lastHitTime = static_cast<float>(glfwGetTime());
            book.health = std::max(0.0f, book.health - damage);
            book.damageSent += static_cast<int>(packetDamage);
            book.pending = true;
            book.sentAt = std::chrono::steady_clock::now();
            remote.anim.damage = 1.0f;
            playSoundEffect("hit_flesh",
                            remote.position + glm::vec3(0.0f, 0.8f, 0.0f), 0.85f);
            std::cout << "[vehicle] ran over player with " << sp.id << std::endl;
        } else if (damageLocalBot(remote.id, damage)) {
            remote.anim.damage = 1.0f;
            playSoundEffect("hit_flesh",
                            remote.position + glm::vec3(0.0f, 0.8f, 0.0f), 0.85f);
            std::cout << "[vehicle] ran over bot with " << sp.id << std::endl;
        }
    }
}

bool Game::fireCommanderMg() {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return false;
    vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::Spec& sp = vehicles::spec(v.type);
    if (vehicles::seatRole(v.type, vehicleSeat_) != vehicles::SEAT_COMMANDER)
        return false;
    if (!sp.hasCupolaMg || !v.cupolaOpen || v.destroyed) return false;
    if (v.commanderMgCooldown > 0.0f) return false;

    const float aimRel = vehicles::wrapDegrees(camera.Yaw - v.yaw - v.turretYaw);
    if (std::abs(aimRel) > kCommanderMgMaxYaw + 0.01f) {
        vehicleToast_ = "COMMANDER MG TRAVERSE LIMIT +/-60 DEG";
        vehicleToastTimer_ = 1.2f;
        return false;
    }
    v.commanderMgYaw = aimRel;
    const glm::vec3 muzzle = commanderMgMuzzleWorld(v, sp);
    const glm::vec3 aimPoint =
        computeVehicleAimPoint(camera.Position, camera.Front, 520.0f);
    glm::vec3 direction = aimPoint - muzzle;
    if (glm::length(direction) < 1e-4f) direction = camera.Front;
    direction = glm::normalize(direction);
    // Small automatic-weapon dispersion.
    const float rx = (static_cast<float>(std::rand()) / RAND_MAX * 2.0f - 1.0f) * 0.012f;
    const float ry = (static_cast<float>(std::rand()) / RAND_MAX * 2.0f - 1.0f) * 0.012f;
    direction = glm::normalize(direction + camera.Right * rx + camera.Up * ry);
    if (!createProjectile(muzzle, direction * 320.0f, 1.6f, 0, 6, ammo::FMJ)) {
        return false;
    }
    v.commanderMgCooldown = 0.085f;
    playSoundEffect("gatling_fire", muzzle, 0.82f);
    return true;
}

bool Game::firePassengerWeapon() {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return false;
    vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::Spec& sp = vehicles::spec(v.type);
    if (vehicles::seatRole(v.type, vehicleSeat_) != vehicles::SEAT_PASSENGER)
        return false;
    const bool sidearm = currentWeapon == PISTOL || currentWeapon == PRO_PISTOL;
    const bool throwable = currentWeapon == GRENADE ||
                           currentWeapon == FLASHBANG ||
                           currentWeapon == SMOKE_GRENADE;
    if ((!sidearm && !throwable) || !currentWeaponInstance) return false;

    const glm::vec3 eye = vehicles::seatEye(v.type, sp, vehicleSeat_, false);
    const float seatSide = eye.x >= 0.0f ? 1.0f : -1.0f;
    const glm::vec3 localAim = worldDirToVehicleLocal(v, camera.Front);
    const float side = std::abs(localAim.x) > 0.2f
                           ? (localAim.x >= 0.0f ? 1.0f : -1.0f)
                           : seatSide;
    const glm::vec3 originLocal(side * (sp.halfWidth + 0.12f),
                                std::max(0.75f, eye.y - 0.05f),
                                eye.z + 0.12f);
    const glm::vec3 fireOrigin =
        vehicles::localToWorld(v.position, v.yaw, originLocal);
    const float maxRange = sidearm ? 280.0f : 80.0f;
    const glm::vec3 aimPoint =
        computeVehicleAimPoint(camera.Position, camera.Front, maxRange);
    glm::vec3 direction = aimPoint - fireOrigin;
    if (glm::length(direction) < 0.05f) direction = camera.Front;
    direction = glm::normalize(direction);
    if (throwable) {
        direction = glm::normalize(direction + glm::vec3(0.0f, 0.10f, 0.0f));
    }

    // Temporarily move the firing ray to the side opening; restore the
    // in-cabin camera immediately after the weapon creates its projectile.
    const glm::vec3 savedPos = camera.Position;
    const glm::vec3 savedFront = camera.Front;
    const glm::vec3 savedRight = camera.Right;
    const glm::vec3 savedUp = camera.Up;
    camera.Position = fireOrigin;
    camera.Front = direction;
    glm::vec3 right = glm::cross(direction, camera.WorldUp);
    if (glm::length(right) < 1e-4f) right = savedRight;
    right = glm::normalize(right);
    const glm::vec3 up = glm::normalize(glm::cross(right, direction));
    camera.Right = right;
    camera.Up = up;
    shoot();
    camera.Position = savedPos;
    camera.Front = savedFront;
    camera.Right = savedRight;
    camera.Up = savedUp;
    return true;
}

bool Game::fireVehicleWeapon() {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return false;
    vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::Spec& sp = vehicles::spec(v.type);
    const vehicles::SeatRole firingRole =
        vehicles::seatRole(v.type, vehicleSeat_);
    const bool gunnerSeat = firingRole == vehicles::SEAT_GUNNER;
    const bool driverGun = firingRole == vehicles::SEAT_DRIVER &&
                           sp.driverCanFireGun;
    if (!gunnerSeat && !driverGun) return false;
    if (v.type == vehicles::VESPA_150_TAP && !v.rifleAttached) {
        vehicleToast_ = "M20 RIFLE IS DETACHED";
        vehicleToastTimer_ = 1.2f;
        return false;
    }
    if (vehicles::ammoOptionCount(v.type) <= 0) return false;
    if (v.destroyed || v.fireCooldown > 0.0f) return false;
    if (v.modules[vehicles::MODULE_GUN_BREECH].destroyed) {
        vehicleToast_ = "GUN BREECH DESTROYED";
        vehicleToastTimer_ = 1.2f;
        return false;
    }
    if (sp.hasTurretNode &&
        v.modules[vehicles::MODULE_TURRET_RING].destroyed &&
        std::abs(v.turretYaw) > 12.0f) {
        vehicleToast_ = "TURRET RING DESTROYED - ALIGN HULL";
        vehicleToastTimer_ = 1.2f;
        return false;
    }

    const vehicles::AmmoOption& ammoOpt =
        vehicles::ammoOption(v.type, v.ammoIndex);

    // Sync the turret heading to this frame's aim before placing the muzzle,
    // so a quick mouse flick cannot fire from last frame's turret position.
    if (sp.hasTurretNode &&
        !v.modules[vehicles::MODULE_TURRET_RING].destroyed) {
        v.turretYaw = vehicles::wrapDegrees(camera.Yaw - v.yaw);
    }

    // The projectile leaves the actual barrel muzzle (rotated with the
    // turret), aimed at the point on the camera's crosshair ray at a fixed
    // distance. This gives real barrel parallax instead of spawning at the eye.
    const glm::vec3 pivotOffset = sp.muzzleLocal - sp.turretPivot;
    glm::quat turretRot(1.0f, 0.0f, 0.0f, 0.0f);
    if (sp.hasTurretNode) {
        turretRot = glm::angleAxis(glm::radians(-v.turretYaw),
                                   glm::vec3(0.0f, 1.0f, 0.0f));
    }
    const glm::vec3 muzzleLocal =
        sp.turretPivot + glm::vec3(turretRot * glm::vec4(pivotOffset, 0.0f));
    const glm::vec3 muzzle =
        vehicles::localToWorld(v.position, v.yaw, muzzleLocal);
    const float maxAimDistance = std::max(60.0f, sp.gunProjectileSpeed *
                                                     sp.gunProjectileLife * 0.8f);
    glm::vec3 aimForward = camera.Front;
    if (driverGun && !sp.hasTurretNode) {
        // Fixed forward-firing gun: shots follow the scooter's heading even
        // while recoil momentarily pitches the driver camera.
        aimForward = vehicles::forwardDir(v.yaw);
    }
    const glm::vec3 aimPoint =
        computeVehicleAimPoint(camera.Position, aimForward, maxAimDistance);
    glm::vec3 direction = aimPoint - muzzle;
    if (glm::length(direction) < 1e-4f) direction = camera.Front;
    direction = glm::normalize(direction);
    if (sp.gunSpread > 0.0f) {
        const float rx = (static_cast<float>(std::rand()) / RAND_MAX * 2.0f - 1.0f) * sp.gunSpread;
        const float ry = (static_cast<float>(std::rand()) / RAND_MAX * 2.0f - 1.0f) * sp.gunSpread;
        direction = glm::normalize(direction + camera.Right * rx + camera.Up * ry);
    }
    // Explosive rounds (HE / HEAT / APHE) detonate on impact; kinetic
    // penetrators (APFSDS / APCR / SABOT) stay solid shot, so switching ammo
    // visibly changes the impact from a blast to a kinetic hit.
    int projectileType = sp.gunProjectileType;
    float projectileSpeed = sp.gunProjectileSpeed;
    if (sp.gunProjectileType == 5) {
        const bool explosive = ammoIsExplosive(ammoOpt.type);
        projectileType = explosive ? 5 : 4;
        if (!explosive) {
            // Kinetic tank rounds use a high-velocity bullet profile with
            // correspondingly flatter trajectory.
            projectileSpeed *= 4.0f;
        }
    }
    if (!createProjectile(muzzle, direction * projectileSpeed,
                          sp.gunProjectileLife, 0, projectileType,
                          ammoOpt.type)) {
        return false;
    }
    v.fireCooldown = sp.gunCooldown;
    if (sp.hasTurretNode) {
        v.turretYaw = vehicles::wrapDegrees(camera.Yaw - v.yaw);
    }
    const bool cannonVehicle = v.type == vehicles::F_AT ||
                               v.type == vehicles::CENTAURO_2;
    const char* sound;
    if (v.type == vehicles::VESPA_150_TAP) {
        sound = "sniper_fire_thunder";
    } else if (cannonVehicle) {
        sound = "rpg_launch";
    } else {
        sound = v.type == vehicles::SISU_GTP ? "shotgun_fire" : "gatling_fire";
    }
    playSoundEffect(sound, muzzle, 0.95f);
    if (sp.gunRecoilPitchDeg > 0.0f || sp.gunRecoilYawDeg > 0.0f ||
        sp.gunRecoilTravel > 0.0f || sp.gunRecoilPushback > 0.0f) {
        v.recoilKick = 1.0f;
        v.recoilYawDir = (static_cast<float>(std::rand()) / RAND_MAX) * 2.0f - 1.0f;
        if (driverGun && sp.gunRecoilPushback > 0.0f) {
            v.speed = glm::clamp(v.speed - sp.gunRecoilPushback,
                                 -sp.maxReverseSpeed, sp.maxForwardSpeed);
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Armour damage and destructible modules
// ---------------------------------------------------------------------------

glm::vec3 Game::vehicleImpactPointFromSource(int index,
                                             const glm::vec3& sourcePos) const {
    if (index < 0 || index >= vehicleCount_) return glm::vec3(0.0f);
    const vehicles::Vehicle& v = vehicleList_[index];
    if (!v.active) return glm::vec3(0.0f);
    const vehicles::Spec& sp = vehicles::spec(v.type);
    const glm::vec3 localSource = worldToVehicleLocal(v, sourcePos);
    glm::vec3 localHit(0.0f, glm::clamp(localSource.y, 0.20f * sp.height,
                                       0.80f * sp.height), 0.0f);
    const float nx = std::abs(localSource.x) / std::max(0.01f, sp.halfWidth);
    const float nz = std::abs(localSource.z) / std::max(0.01f, sp.halfLength);
    if (nx >= nz) {
        localHit.x = (localSource.x >= 0.0f ? 1.0f : -1.0f) * sp.halfWidth;
    } else {
        localHit.z = (localSource.z >= 0.0f ? 1.0f : -1.0f) * sp.halfLength;
    }
    return vehicles::localToWorld(v.position, v.yaw, localHit);
}

void Game::damageVehicleModule(int index, int module, float amount) {
    if (index < 0 || index >= vehicleCount_ || amount <= 0.0f) return;
    if (module < 0 || module >= vehicles::MODULE_COUNT) return;
    vehicles::Vehicle& v = vehicleList_[index];
    if (!v.active || v.destroyed) return;
    vehicles::ModuleState& state = v.modules[static_cast<size_t>(module)];
    if (state.destroyed) return;
    state.health = std::max(0.0f, state.health - amount);
    if (state.health > 0.0f) return;
    state.health = 0.0f;
    state.destroyed = true;
    const vehicles::Spec& sp = vehicles::spec(v.type);
    std::cout << "[vehicle] " << sp.id << " module destroyed: "
              << vehicles::moduleName(module) << std::endl;
    if (activeVehicle_ == index) {
        vehicleToast_ = std::string("MODULE DESTROYED: ") +
                        vehicles::moduleName(module);
        vehicleToastTimer_ = 2.4f;
        playSoundEffect("explosion",
                        vehicles::localToWorld(v.position, v.yaw,
                                               glm::vec3(0.0f, sp.height * 0.5f, 0.0f)),
                        0.35f, 1.5f);
    }
    switch (module) {
        case vehicles::MODULE_AMMO_RACK:
            v.ammoDetonationTimer = std::max(v.ammoDetonationTimer, 1.8f);
            break;
        case vehicles::MODULE_FUEL_TANK:
            v.fireTime = std::max(v.fireTime, 10.0f);
            break;
        case vehicles::MODULE_ENGINE:
        case vehicles::MODULE_TRANSMISSION:
            v.speed *= 0.35f;
            break;
        default:
            break;
    }
}

void Game::applyVehicleDamage(int index, float damage, ammo::Type ammoType,
                              const glm::vec3& sourcePos,
                              const glm::vec3& hitPoint,
                              const glm::vec3& impactDir,
                              bool explosion, int projectileType) {
    if (index < 0 || index >= vehicleCount_ || damage <= 0.0f) return;
    vehicles::Vehicle& v = vehicleList_[index];
    if (!v.active || v.destroyed) return;
    const vehicles::Spec& sp = vehicles::spec(v.type);
    const glm::vec3 localHit = worldToVehicleLocal(v, hitPoint);
    glm::vec3 dir = impactDir;
    if (glm::length(dir) < 1e-5f) dir = glm::normalize(hitPoint - sourcePos);
    if (glm::length(dir) < 1e-5f) dir = glm::vec3(0.0f, -1.0f, 0.0f);
    const glm::vec3 localDir = worldDirToVehicleLocal(v, glm::normalize(dir));
    const float armor = armorForDirection(sp, localDir);
    const float penetration =
        ammo::spec(ammoType).penetration * 100.0f *
        (projectileType >= 0 ? projectilePenetrationScale(projectileType) : 1.0f);
    if (penetration <= armor) {
        if (activeVehicle_ == index) {
            char buf[96];
            std::snprintf(buf, sizeof(buf), "BOUNCED  %s  %d < %d ARMOUR",
                          ammo::name(ammoType), static_cast<int>(penetration),
                          static_cast<int>(armor));
            vehicleToast_ = buf;
            vehicleToastTimer_ = 1.4f;
        }
        playSoundEffect("bullet_impact", hitPoint, 0.8f, 0.8f);
        return;
    }

    const int module = selectVehicleModule(sp, localHit);
    vehicles::ModuleState& state = v.modules[static_cast<size_t>(module)];
    const float moduleDamage = damage * (explosion ? 0.80f : 0.90f);
    if (!state.destroyed) {
        damageVehicleModule(index, module, moduleDamage);
    }
    // Some penetrated spall/crew damage is applied even if a module already
    // died; repeated penetrations eventually knock out the crew.  The
    // Centauro's anti-spall liner reduces secondary crew damage.
    const float crewScale = (v.type == vehicles::CENTAURO_2) ? 0.26f : 0.38f;
    v.crewHealth -= damage * (explosion ? crewScale * 1.45f : crewScale);
    if (activeVehicle_ == index) {
        char buf[112];
        std::snprintf(buf, sizeof(buf), "PENETRATED %s  %s  CREW %d%%",
                      ammo::name(ammoType), vehicles::moduleName(module),
                      static_cast<int>(std::max(0.0f, v.crewHealth)));
        vehicleToast_ = buf;
        vehicleToastTimer_ = 1.8f;
    }
    playSoundEffect("bullet_impact", hitPoint, 0.95f, 0.65f);
    std::cout << "[vehicle] " << sp.id << " penetrated by "
              << ammo::name(ammoType) << " (pen "
              << static_cast<int>(penetration) << " vs armour "
              << static_cast<int>(armor) << "), module "
              << vehicles::moduleName(module) << std::endl;
    if (networkClient && networkClient->isConnected() &&
        !suppressVehicleDamageBroadcast_) {
        VehicleDamagePacket pkt{};
        pkt.vehicleIndex = static_cast<uint8_t>(index);
        pkt.ammoType = static_cast<uint8_t>(ammoType);
        pkt.projectileType = static_cast<uint8_t>(projectileType >= 0
                                                      ? projectileType : 0);
        pkt.flags = explosion ? 1u : 0u;
        pkt.damage = damage;
        pkt.localHitX = localHit.x;
        pkt.localHitY = localHit.y;
        pkt.localHitZ = localHit.z;
        pkt.localDirX = localDir.x;
        pkt.localDirY = localDir.y;
        pkt.localDirZ = localDir.z;
        networkClient->sendVehicleDamage(pkt);
    }
    if (v.crewHealth <= 0.0f) {
        v.crewHealth = 0.0f;
        destroyVehicle(index);
    }
}

void Game::destroyVehicle(int index) {
    if (index < 0 || index >= vehicleCount_) return;
    vehicles::Vehicle& v = vehicleList_[index];
    if (!v.active || v.destroyed) return;
    v.destroyed = true;
    v.speed = 0.0f;
    v.steer = 0.0f;
    v.fireTime = 0.0f;
    v.ammoDetonationTimer = 0.0f;
    const vehicles::Spec& sp = vehicles::spec(v.type);
    const glm::vec3 at = v.position + glm::vec3(0.0f, sp.height * 0.4f, 0.0f);
    for (int i = 0; i < MAX_EXPLOSIONS; ++i) {
        if (explosions[i].active) continue;
        explosions[i].position = at;
        explosions[i].scale = 0.5f;
        explosions[i].maxScale = std::max(4.0f, sp.height * 1.4f);
        explosions[i].lifetime = 0.75f;
        explosions[i].active = true;
        explosions[i].color = glm::vec3(1.0f, 0.45f, 0.08f);
        break;
    }
    playSoundEffect("explosion", at, 1.0f);
    std::cout << "[vehicle] destroyed " << sp.id << std::endl;
    if (activeVehicle_ == index) {
        clearVehicleOccupancy();
        playerPos = v.position;
        playerVelocity = glm::vec3(0.0f);
        camera.Zoom = kDefaultFov;
        if (!isDead) {
            playerHealth = 0.0f;
            dieLocally();
        }
    }
}

void Game::applyExplosionToVehicles(const glm::vec3& position, float radius,
                                    float damage, ammo::Type ammoType) {
    if (radius <= 0.0f || damage <= 0.0f) return;
    for (int i = 0; i < vehicleCount_; ++i) {
        vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active || v.destroyed) continue;
        if (i == activeVehicle_) continue;   // routed through applyPlayerDamage
        const vehicles::Spec& sp = vehicles::spec(v.type);
        const glm::vec3 local = worldToVehicleLocal(v, position);
        glm::vec3 clamped(std::clamp(local.x, -sp.halfWidth, sp.halfWidth),
                          std::clamp(local.y, 0.0f, sp.height),
                          std::clamp(local.z, -sp.halfLength, sp.halfLength));
        const glm::vec3 nearest = vehicles::localToWorld(v.position, v.yaw, clamped);
        const float dist = glm::length(nearest - position);
        if (dist >= radius) continue;
        glm::vec3 dir = nearest - position;
        if (glm::length(dir) < 1e-4f) dir = glm::vec3(0.0f, 1.0f, 0.0f);
        applyVehicleDamage(i, damage, ammoType, position, nearest,
                           glm::normalize(dir), true);
    }
}

void Game::updateVehicleModules(float deltaTime) {
    for (int i = 0; i < vehicleCount_; ++i) {
        vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active || v.destroyed) continue;
        if (v.ammoDetonationTimer > 0.0f) {
            v.ammoDetonationTimer -= deltaTime;
            if (v.ammoDetonationTimer <= 0.0f) {
                v.ammoDetonationTimer = 0.0f;
                destroyVehicle(i);
                continue;
            }
        }
        if (v.fireTime > 0.0f) {
            v.fireTime = std::max(0.0f, v.fireTime - deltaTime);
            v.crewHealth -= 4.5f * deltaTime;
            if (activeVehicle_ == i && vehicleToastTimer_ <= 0.2f) {
                vehicleToast_ = "FUEL TANK FIRE";
                vehicleToastTimer_ = 0.5f;
            }
            if (v.crewHealth <= 0.0f) {
                v.crewHealth = 0.0f;
                destroyVehicle(i);
                continue;
            }
        }
    }
}

void Game::sendLocalNetworkVehicleState() {
    if (!networkClient || !networkClient->isConnected()) {
        lastSentNetworkVehicle_ = -1;
        return;
    }
    if (!currentMap || mapLoader_.isLoading()) return;

    auto buildPacket = [&](int idx, bool controlled) {
        VehicleStatePacket pkt{};
        const vehicles::Vehicle& veh = vehicleList_[idx];
        pkt.vehicleIndex = static_cast<uint8_t>(idx);
        pkt.vehicleType = static_cast<uint8_t>(veh.type);
        pkt.flags = 0;
        if (controlled) pkt.flags |= VEHICLE_NET_CONTROLLED;
        if (veh.destroyed) pkt.flags |= VEHICLE_NET_DESTROYED;
        if (veh.cupolaOpen) pkt.flags |= VEHICLE_NET_CUPOLA_OPEN;
        if (veh.rifleAttached) pkt.flags |= VEHICLE_NET_RIFLE_ATTACHED;
        pkt.seat = controlled ? static_cast<uint8_t>(vehicleSeat_) : 255;
        pkt.posX = veh.position.x;
        pkt.posY = veh.position.y;
        pkt.posZ = veh.position.z;
        pkt.yaw = veh.yaw;
        pkt.speed = veh.speed;
        pkt.steer = veh.steer;
        pkt.wheelSpin = veh.wheelSpin;
        pkt.turretYaw = veh.turretYaw;
        pkt.commanderMgYaw = veh.commanderMgYaw;
        pkt.recoilKick = veh.recoilKick;
        pkt.recoilYawDir = veh.recoilYawDir;
        pkt.ammoIndex = static_cast<int8_t>(veh.ammoIndex);
        pkt.crewHealth = veh.crewHealth;
        for (int m = 0; m < vehicles::MODULE_COUNT; ++m) {
            pkt.moduleHealth[m] = veh.modules[static_cast<size_t>(m)].health;
        }
        pkt.fireTime = veh.fireTime;
        pkt.ammoDetonationTimer = veh.ammoDetonationTimer;
        pkt.occupantId = controlled ? networkClient->getClientId() : 0;
        return pkt;
    };

    if (activeVehicle_ >= 0 && activeVehicle_ < vehicleCount_) {
        if (lastSentNetworkVehicle_ >= 0 &&
            lastSentNetworkVehicle_ != activeVehicle_ &&
            lastSentNetworkVehicle_ < vehicleCount_) {
            networkClient->sendVehicleState(
                buildPacket(lastSentNetworkVehicle_, false));
        }
        networkClient->sendVehicleState(buildPacket(activeVehicle_, true));
        lastSentNetworkVehicle_ = activeVehicle_;
    } else if (lastSentNetworkVehicle_ >= 0 &&
               lastSentNetworkVehicle_ < vehicleCount_) {
        // Final unoccupied snapshot so other clients keep the parked position
        // and see the occupant leave this vehicle.
        networkClient->sendVehicleState(
            buildPacket(lastSentNetworkVehicle_, false));
        lastSentNetworkVehicle_ = -1;
    }
}

void Game::applyRemoteVehicleState(const VehicleStatePacket& packet) {
    const int idx = static_cast<int>(packet.vehicleIndex);
    if (!currentMap || mapLoader_.isLoading()) {
        pendingRemoteVehicleStates_[idx] = packet;
        return;
    }
    if (idx < 0 || idx >= vehicleCount_) return;
    if (idx == activeVehicle_) return; // our own vehicle is locally authoritative

    const uint32_t senderId = packet.header.clientId;
    const uint32_t occupantId = packet.occupantId;
    for (int i = 0; i < vehicleCount_; ++i) {
        vehicles::Vehicle& other = vehicleList_[i];
        for (uint32_t& seatId : other.remoteOccupants) {
            if (seatId != 0 && (seatId == senderId ||
                                (occupantId != 0 && seatId == occupantId))) {
                seatId = 0;
            }
        }
    }

    vehicles::Vehicle& v = vehicleList_[idx];
    if (packet.vehicleType < vehicles::TYPE_COUNT &&
        static_cast<vehicles::Type>(packet.vehicleType) != v.type) {
        v.type = static_cast<vehicles::Type>(packet.vehicleType);
        vehicleInstances_[idx].init(vehicleModels_[packet.vehicleType].get());
    }

    const bool controlled = (packet.flags & VEHICLE_NET_CONTROLLED) != 0;
    if (controlled && occupantId != 0 && packet.seat < vehicles::kMaxSeats) {
        v.remoteOccupants[packet.seat] = occupantId;
    }

    const bool wasDestroyed = v.destroyed;
    v.active = true;
    v.position = glm::vec3(packet.posX, packet.posY, packet.posZ);
    v.yaw = vehicles::wrapDegrees(packet.yaw);
    v.speed = packet.speed;
    v.steer = glm::clamp(packet.steer, -1.0f, 1.0f);
    v.wheelSpin = packet.wheelSpin;
    v.turretYaw = vehicles::wrapDegrees(packet.turretYaw);
    v.commanderMgYaw = glm::clamp(packet.commanderMgYaw, -180.0f, 180.0f);
    v.recoilKick = glm::clamp(packet.recoilKick, 0.0f, 1.0f);
    v.recoilYawDir = glm::clamp(packet.recoilYawDir, -1.0f, 1.0f);
    v.ammoIndex = std::clamp(static_cast<int>(packet.ammoIndex), 0,
                             std::max(0, vehicles::ammoOptionCount(v.type) - 1));
    v.cupolaOpen = (packet.flags & VEHICLE_NET_CUPOLA_OPEN) != 0;
    v.rifleAttached = (packet.flags & VEHICLE_NET_RIFLE_ATTACHED) != 0;
    v.crewHealth = glm::clamp(packet.crewHealth, 0.0f, 100.0f);
    for (int m = 0; m < vehicles::MODULE_COUNT; ++m) {
        float health = std::clamp(packet.moduleHealth[m], 0.0f,
                                  vehicles::moduleMaxHealth(m));
        v.modules[static_cast<size_t>(m)].health = health;
        v.modules[static_cast<size_t>(m)].destroyed = health <= 0.0f;
    }
    v.fireTime = std::max(0.0f, packet.fireTime);
    v.ammoDetonationTimer = std::max(0.0f, packet.ammoDetonationTimer);

    const bool netDestroyed = (packet.flags & VEHICLE_NET_DESTROYED) != 0;
    if (netDestroyed && !wasDestroyed) {
        destroyVehicle(idx);
    } else {
        v.destroyed = netDestroyed || wasDestroyed;
        if (v.destroyed) {
            v.speed = 0.0f;
            v.steer = 0.0f;
        }
    }
}

void Game::applyRemoteVehicleDamage(const VehicleDamagePacket& packet) {
    if (!currentMap || mapLoader_.isLoading()) return;
    const int idx = static_cast<int>(packet.vehicleIndex);
    if (idx < 0 || idx >= vehicleCount_ || !vehicleList_[idx].active) return;
    if (packet.ammoType >= ammo::COUNT) return;
    if (!std::isfinite(packet.damage) || packet.damage <= 0.0f) return;
    vehicles::Vehicle& v = vehicleList_[idx];
    glm::vec3 localDir(packet.localDirX, packet.localDirY, packet.localDirZ);
    if (glm::length(localDir) < 1e-4f) localDir = glm::vec3(0.0f, 0.0f, -1.0f);
    localDir = glm::normalize(localDir);
    const glm::vec3 localHit(packet.localHitX, packet.localHitY, packet.localHitZ);
    const glm::vec3 hit = vehicles::localToWorld(v.position, v.yaw, localHit);
    const glm::vec3 origin = vehicles::localToWorld(v.position, v.yaw,
                                                    glm::vec3(0.0f));
    glm::vec3 dir = vehicles::localToWorld(v.position, v.yaw, localDir) - origin;
    if (glm::length(dir) < 1e-4f) dir = glm::vec3(0.0f, 0.0f, -1.0f);
    dir = glm::normalize(dir);
    const glm::vec3 source = hit - dir * 3.0f;
    const bool oldSuppress = suppressVehicleDamageBroadcast_;
    suppressVehicleDamageBroadcast_ = true;
    applyVehicleDamage(idx, std::min(packet.damage, 5000.0f),
                       static_cast<ammo::Type>(packet.ammoType),
                       source, hit, dir, (packet.flags & 1u) != 0,
                       static_cast<int>(packet.projectileType));
    suppressVehicleDamageBroadcast_ = oldSuppress;
}

bool Game::checkProjectileVehicleCollision(Projectile& projectile) {
    if (projectile.type == 9 || vehicleCount_ <= 0) return false;
    const glm::vec3 from = projectileSegmentStart(projectile);
    const glm::vec3 to = projectile.position;
    const glm::vec3 seg = to - from;
    const float segLen = glm::length(seg);
    if (segLen < 1e-4f) return false;

    int bestVehicle = -1;
    float bestT = 1.0f + 1e-4f;
    glm::vec3 bestPoint = to;
    for (int i = 0; i < vehicleCount_; ++i) {
        const vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active || v.destroyed) continue;
        if (i == activeVehicle_ && projectile.owner == 0) continue; // own vehicle
        const vehicles::Spec& sp = vehicles::spec(v.type);
        const glm::vec3 lf = worldToVehicleLocal(v, from);
        const glm::vec3 lt = worldToVehicleLocal(v, to);
        const glm::vec3 ld = lt - lf;
        float tMin = 0.0f, tMax = 1.0f;
        bool hit = true;
        const auto slab = [&](float p0, float d, float mn, float mx) {
            if (!hit) return;
            if (std::abs(d) < 1e-7f) {
                if (p0 < mn || p0 > mx) hit = false;
                return;
            }
            float t1 = (mn - p0) / d;
            float t2 = (mx - p0) / d;
            if (t1 > t2) std::swap(t1, t2);
            tMin = std::max(tMin, t1);
            tMax = std::min(tMax, t2);
            if (tMin > tMax) hit = false;
        };
        slab(lf.x, ld.x, -sp.halfWidth, sp.halfWidth);
        slab(lf.y, ld.y, 0.0f, sp.height);
        slab(lf.z, ld.z, -sp.halfLength, sp.halfLength);
        if (!hit || tMin > 1.0f || tMin < 0.0f) continue;
        if (tMin < bestT) {
            bestT = tMin;
            bestVehicle = i;
            bestPoint = from + seg * tMin;
        }
    }
    if (bestVehicle < 0) return false;

    projectile.position = bestPoint;
    const bool kinetic = projectileIsKinetic(projectile.type);
    if (projectile.isFragment) {
        projectile.active = false;
        if (activeProjectiles > 0) --activeProjectiles;
        return true;
    }
    if (kinetic) {
        if (projectile.owner == 0) {
            const float dmg = ammoDamage(projectile, 1.0f);
            const glm::vec3 dir = segLen > 1e-4f ? seg / segLen : glm::vec3(0.0f);
            applyVehicleDamage(bestVehicle, dmg, projectile.ammoType,
                               from, bestPoint, dir, false, projectile.type);
        }
        playSoundEffect("bullet_impact", bestPoint, 0.7f, 0.9f);
        projectile.active = false;
        if (activeProjectiles > 0) --activeProjectiles;
        return true;
    }
    if (projectile.type == 5 || projectile.type == 1) {
        if (!projectile.detonated) {
            projectile.detonated = true;
            projectile.active = false;
            if (activeProjectiles > 0) --activeProjectiles;
            createSimpleExplosion(bestPoint, &projectile);
        }
        return true;
    }
    if (projectile.type == 2) {
        if (!projectile.detonated) {
            projectile.detonated = true;
            projectile.active = false;
            if (activeProjectiles > 0) --activeProjectiles;
            createFlashbangEffect(bestPoint);
        }
        return true;
    }
    if (projectile.type == 8) {
        if (!projectile.detonated) {
            projectile.detonated = true;
            projectile.active = false;
            if (activeProjectiles > 0) --activeProjectiles;
            spawnSmokeCloud(bestPoint);
        }
        return true;
    }
    return false;
}

bool Game::spawnVehicle(vehicles::Type type, const glm::vec3& requestedPos,
                        float yaw) {
    if (!currentMap || !vehiclesAvailable()) return false;
    const int tid = static_cast<int>(type);
    if (tid < 0 || tid >= vehicles::TYPE_COUNT) return false;
    if (!vehicleModels_[tid]) return false;
    if (vehicleCount_ >= vehicles::kMaxActive) return false;
    const vehicles::Spec& sp = vehicles::spec(type);
    glm::vec3 pos = requestedPos;
    float floorY = pos.y;
    if (currentMap->getFloorBelow(pos + glm::vec3(0.0f, 1.0f, 0.0f), 0.6f,
                                  8.0f, floorY)) {
        pos.y = floorY + 0.02f;
    }
    if (vehiclePlacementBlocked(pos, yaw, sp)) {
        bool found = false;
        for (float r : {2.0f, 4.0f, 6.0f, 9.0f, 13.0f}) {
            for (int k = 0; k < 12; ++k) {
                const float ang = static_cast<float>(k) * glm::pi<float>() / 6.0f;
                glm::vec3 candidate = requestedPos +
                    glm::vec3(std::cos(ang) * r, 0.0f, std::sin(ang) * r);
                float fy = candidate.y;
                if (currentMap->getFloorBelow(candidate + glm::vec3(0.0f, 1.0f, 0.0f),
                                              0.6f, 8.0f, fy)) {
                    candidate.y = fy + 0.02f;
                }
                if (!vehiclePlacementBlocked(candidate, yaw, sp)) {
                    pos = candidate;
                    found = true;
                    break;
                }
            }
            if (found) break;
        }
        if (!found) return false;
    }
    const int idx = vehicleCount_;
    vehicles::Vehicle& v = vehicleList_[idx];
    v = vehicles::Vehicle{};
    v.resetModules();
    v.type = type;
    v.active = true;
    v.position = pos;
    v.yaw = yaw;
    v.spawnPosition = pos;
    v.spawnYaw = yaw;
    vehicleInstances_[idx].init(vehicleModels_[tid].get());
    ++vehicleCount_;
    for (bool& held : vehicleAmmoKeyHeld_) held = false;
    return true;
}

bool Game::despawnVehicleByName(const std::string& name) {
    const std::string wanted = name;
    if (wanted.empty()) {
        if (activeVehicle_ >= 0) {
            clearVehicleOccupancy();
            camera.Zoom = kDefaultFov;
        }
        for (int i = 0; i < vehicleCount_; ++i) {
            vehicleList_[i] = vehicles::Vehicle{};
        }
        vehicleCount_ = 0;
        return true;
    }
    bool removed = false;
    for (int i = vehicleCount_ - 1; i >= 0; --i) {
        const vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active) continue;
        const vehicles::Spec& sp = vehicles::spec(v.type);
        if (wanted != sp.id) continue;
        if (activeVehicle_ == i) {
            clearVehicleOccupancy();
            camera.Zoom = kDefaultFov;
        } else if (activeVehicle_ > i) {
            --activeVehicle_;
        }
        for (int j = i; j + 1 < vehicleCount_; ++j) {
            vehicleList_[j] = vehicleList_[j + 1];
            vehicleInstances_[j] = std::move(vehicleInstances_[j + 1]);
        }
        if (vehicleCount_ > 0) {
            vehicleList_[vehicleCount_ - 1] = vehicles::Vehicle{};
        }
        --vehicleCount_;
        removed = true;
    }
    return removed;
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

void Game::renderVehicles() {
    if (!currentMap || vehicleCount_ <= 0) return;
    for (int i = 0; i < vehicleCount_; ++i) {
        const vehicles::Vehicle& v = vehicleList_[i];
        if (!v.active) continue;
        const vehicles::Spec& sp = vehicles::spec(v.type);
        const int tid = static_cast<int>(v.type);
        GltfModel* model = vehicleModels_[tid].get();
        if (!model) continue;
        GltfInstance& inst = vehicleInstances_[i];
        if (!inst.valid()) inst.init(model);
        if (!inst.valid()) continue;

        const glm::mat4 root = vehicles::transform(v.position, v.yaw);
        const bool seatedHere = (i == activeVehicle_);
        const bool hideExterior = seatedHere && sp.separateInterior;

        if (!hideExterior) {
            inst.clearNodeOverrides();
            const int nodeCount = model->nodeCount();
            for (int n = 0; n < nodeCount; ++n) {
                const std::string& name = model->node(n).name;
                if (name.rfind("wheel_", 0) == 0) {
                    const float z = model->node(n).translation.z;
                    const bool front = z > 0.05f;
                    const float steer = front ? glm::radians(v.steer * sp.maxSteerDeg) : 0.0f;
                    glm::quat qSteer = glm::angleAxis(steer, glm::vec3(0.0f, 1.0f, 0.0f));
                    glm::quat qSpin = glm::angleAxis(v.wheelSpin, glm::vec3(1.0f, 0.0f, 0.0f));
                    inst.setNodeRotationOffset(n, qSteer * qSpin);
                } else if (name == "turret") {
                    inst.setNodeRotationOffset(
                        n, glm::angleAxis(glm::radians(-v.turretYaw),
                                          glm::vec3(0.0f, 1.0f, 0.0f)));
                } else if (name == "gun" && sp.gunRecoilTravel > 0.0f) {
                    if (!v.rifleAttached) {
                        // Detached from the scooter: park the node out of
                        // sight (the detached model is rendered separately).
                        inst.setNodeTranslationOffset(n,
                            glm::vec3(0.0f, -10000.0f, 0.0f));
                    } else {
                        inst.setNodeTranslationOffset(
                            n, glm::vec3(0.0f, 0.0f,
                                         -sp.gunRecoilTravel * v.recoilKick));
                    }
                } else if (name == "commander_mg" && sp.hasCupolaMg) {
                    const glm::quat qTurret = glm::angleAxis(
                        glm::radians(-v.turretYaw), glm::vec3(0.0f, 1.0f, 0.0f));
                    const glm::quat qMg = glm::angleAxis(
                        glm::radians(-v.commanderMgYaw),
                        glm::vec3(0.0f, 1.0f, 0.0f));
                    const glm::vec3 desired = sp.turretPivot + glm::vec3(
                        qTurret * glm::vec4(sp.commanderMgPivot - sp.turretPivot,
                                            0.0f));
                    inst.setNodeTranslationOffset(n, desired - sp.commanderMgPivot);
                    inst.setNodeRotationOffset(n, qTurret * qMg);
                }
            }
            inst.setPose(-1, 0.0f, 0.0f);
            inst.update();
            const glm::vec3 tint = v.destroyed
                ? glm::vec3(0.23f, 0.24f, 0.25f)
                : (seatedHere ? glm::vec3(1.35f) : glm::vec3(1.0f));
            renderer.submitModel(model, &inst, root, tint);
        }

        if (seatedHere && sp.separateInterior && centauroInteriorModel_) {
            if (!centauroInteriorInstance_.valid()) {
                centauroInteriorInstance_.init(centauroInteriorModel_.get());
            }
            centauroInteriorInstance_.clearNodeOverrides();
            centauroInteriorInstance_.setPose(-1, 0.0f, 0.0f);
            centauroInteriorInstance_.update();
            renderer.submitModel(centauroInteriorModel_.get(),
                                 &centauroInteriorInstance_, root,
                                 glm::vec3(1.85f));
        }

        // Burning engine/fuel or an ammo-rack cook-off is visible from outside.
        if ((v.fireTime > 0.0f || v.ammoDetonationTimer > 0.0f) && !v.destroyed) {
            const float t = static_cast<float>(glfwGetTime());
            for (int k = 0; k < 4; ++k) {
                const float phase = t * 5.0f + static_cast<float>(k) * 1.7f;
                const glm::vec3 local((k % 2 ? 1.0f : -1.0f) * sp.halfWidth * 0.35f,
                                      sp.height * (0.28f + 0.12f * std::sin(phase)),
                                      -sp.halfLength * (0.25f + 0.18f * k));
                glm::mat4 cube = glm::translate(
                    glm::mat4(1.0f), vehicles::localToWorld(v.position, v.yaw, local));
                cube = glm::scale(cube, glm::vec3(0.28f + 0.10f * std::sin(phase * 1.3f),
                                                  0.45f + 0.15f * std::cos(phase),
                                                  0.28f));
                renderer.drawCube(cube, glm::vec3(1.0f, 0.42f + 0.1f * std::sin(phase),
                                                  0.08f));
            }
        }
    }
}

bool Game::vehicleGunSightActive() const {
    if (activeVehicle_ < 0 || activeVehicle_ >= vehicleCount_) return false;
    const vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    if (vehicles::seatRole(v.type, vehicleSeat_) != vehicles::SEAT_GUNNER)
        return false;
    if (!v.active || v.destroyed) return false;
    if (v.modules[vehicles::MODULE_OPTICS].destroyed) return false;
    return vehicles::isFSeries(v.type) || v.type == vehicles::CENTAURO_2;
}

void Game::renderVehicleGunSight() {
    if (!window || !vehicleGunSightActive()) return;
    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const float cx = b.centerX();
    const float cy = b.centerY();
    const float radius = 258.0f;
    auto quad = [&](float qx, float qy, float qw, float qh,
                    const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(qx, qy, 0.0f));
        m = glm::scale(m, glm::vec3(qw, qh, 1.0f));
        renderer.drawColoredQuad(m, color);
    };
    const glm::vec3 black(0.0f, 0.0f, 0.0f);
    const glm::vec3 ring(0.16f, 0.19f, 0.17f);
    const glm::vec3 reticle(0.12f, 0.14f, 0.12f);
    const glm::vec3 dot(0.85f, 0.18f, 0.12f);
    const int strips = 96;
    const float stripW = b.width() / static_cast<float>(strips) + 1.0f;
    for (int i = 0; i < strips; ++i) {
        const float x = b.left + (static_cast<float>(i) + 0.5f) * b.width() /
                                              static_cast<float>(strips);
        const float dx = x - cx;
        const float half = std::abs(dx) < radius
                               ? std::sqrt(radius * radius - dx * dx) : 0.0f;
        const float topH = (cy - half) - b.top;
        if (topH > 0.0f) quad(x, b.top + topH * 0.5f, stripW, topH, black);
        const float bottomY = cy + half;
        const float bottomH = b.bottom - bottomY;
        if (bottomH > 0.0f) quad(x, bottomY + bottomH * 0.5f, stripW, bottomH, black);
        if (half > 0.0f) {
            quad(x, cy - half - 1.0f, stripW, 2.0f, ring);
            quad(x, cy + half + 1.0f, stripW, 2.0f, ring);
        }
    }
    // Tank gunner reticle: centre gap, cross arms and range ticks.
    const float gap = 12.0f;
    const float armX = radius - 20.0f;
    const float armY = radius * 0.55f;
    quad(cx - (gap + armX) * 0.5f, cy, armX - gap, 1.5f, reticle);
    quad(cx + (gap + armX) * 0.5f, cy, armX - gap, 1.5f, reticle);
    quad(cx, cy - (gap + armY) * 0.5f, 1.5f, armY - gap, reticle);
    quad(cx, cy + (gap + armY) * 0.5f, 1.5f, armY - gap, reticle);
    for (float off : {45.0f, 90.0f, 135.0f, 180.0f, 225.0f}) {
        quad(cx + off, cy, 2.0f, 8.0f, reticle);
        quad(cx - off, cy, 2.0f, 8.0f, reticle);
    }
    for (float off : {45.0f, 90.0f, 135.0f, 180.0f}) {
        quad(cx, cy + off, 8.0f, 2.0f, reticle);
        quad(cx, cy - off, 8.0f, 2.0f, reticle);
    }
    quad(cx, cy, 3.2f, 3.2f, dot);
    const vehicles::Vehicle& v = vehicleList_[activeVehicle_];
    const vehicles::AmmoOption& ammo = vehicles::ammoOption(v.type, v.ammoIndex);
    const std::string label = std::string("GUNNER SIGHT  -  ") + ammo.label;
    renderer.drawTextColored(label,
                             cx - renderer.getTextWidth(label, 0.25f) * 0.5f,
                             cy + radius - 42.0f, 0.25f,
                             glm::vec3(0.55f, 0.78f, 0.58f));
}

void Game::renderVehicleHUD() {
    if (!window || !vehiclesAvailable()) return;
    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const float left = b.left, right = b.right, top = b.top, bottom = b.bottom;
    const glm::vec3 kPanel(0.045f, 0.055f, 0.070f);
    const glm::vec3 kGold(1.0f, 0.82f, 0.30f);
    const glm::vec3 kLabel(0.72f, 0.76f, 0.82f);
    const glm::vec3 kGreen(0.25f, 0.90f, 0.35f);
    auto panel = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };

    if (activeDeployedRifle_ >= 0 && activeDeployedRifle_ < kMaxDeployedRifles &&
        deployedRifles_[activeDeployedRifle_].active) {
        const DeployedRifle& r = deployedRifles_[activeDeployedRifle_];
        const float w = 340.0f, h = 82.0f;
        const float x = std::max((left + right) * 0.5f - w * 0.5f,
                                 left + 278.0f);
        const float y = bottom - h - 86.0f;
        panel(x + w * 0.5f, y + h * 0.5f, w, h, kPanel);
        panel(x + w * 0.5f, y + 1.0f, w, 2.0f, kGold * 0.85f);
        renderer.drawTextColored("M20 RECOILLESS RIFLE",
                                 x + 10.0f, y + 5.0f, 0.34f, kGold);
        const vehicles::AmmoOption& ammo =
            vehicles::ammoOption(vehicles::VESPA_150_TAP, r.ammoIndex);
        char infoBuf[128];
        std::snprintf(infoBuf, sizeof(infoBuf), "AMMO %d/2: %s   [1-2 / SCROLL]",
                      r.ammoIndex + 1, ammo.label);
        renderer.drawTextColored(infoBuf, x + 10.0f, y + 24.0f, 0.25f, kGreen);
        const float cooldownPct = r.cooldown > 0.0f
            ? std::clamp(1.0f - r.cooldown /
                         std::max(0.01f, vehicles::spec(vehicles::VESPA_150_TAP).gunCooldown),
                         0.0f, 1.0f)
            : 1.0f;
        panel(x + 10.0f + (w - 20.0f) * 0.5f, y + 45.0f, w - 20.0f, 4.0f,
              glm::vec3(0.10f, 0.11f, 0.13f));
        if (cooldownPct > 0.0f) {
            panel(x + 10.0f + (w - 20.0f) * cooldownPct * 0.5f, y + 44.0f,
                  (w - 20.0f) * cooldownPct, 5.0f,
                  cooldownPct >= 1.0f ? kGreen : kGold);
        }
        renderer.drawTextFit("MOUSE AIM  LMB FIRE  " +
                                 settings::keyName(keyBindings.pickup) +
                                 " LEAVE RIFLE",
                             x + 10.0f, y + 58.0f, w - 20.0f, 0.23f);
        if (vehicleToastTimer_ > 0.0f && !vehicleToast_.empty()) {
            const float scale = 0.32f;
            const float tw = renderer.getTextWidth(vehicleToast_, scale);
            renderer.drawTextColored(vehicleToast_,
                                     (left + right) * 0.5f - tw * 0.5f,
                                     top + 102.0f, scale, kGreen);
        }
        return;
    }

    if (activeVehicle_ >= 0 && activeVehicle_ < vehicleCount_) {
        const vehicles::Vehicle& v = vehicleList_[activeVehicle_];
        const vehicles::Spec& sp = vehicles::spec(v.type);
        const float w = 340.0f, h = 96.0f;
        // Keep clear of the armour/module panel on the bottom-left.
        const float x = std::max((left + right) * 0.5f - w * 0.5f,
                                 left + 278.0f);
        const float y = bottom - h - 86.0f;
        panel(x + w * 0.5f, y + h * 0.5f, w, h, kPanel);
        panel(x + w * 0.5f, y + 1.0f, w, 2.0f, kGold * 0.85f);
        renderer.drawTextColored(sp.displayName, x + 10.0f, y + 5.0f, 0.34f, kGold);
        const vehicles::SeatRole role = vehicles::seatRole(v.type, vehicleSeat_);
        char seatBuf[96];
        const float kmh = std::abs(v.speed) * 3.6f;
        if (role == vehicles::SEAT_COMMANDER) {
            std::snprintf(seatBuf, sizeof(seatBuf),
                          "SEAT: %s [CUPOLA %s]   SPEED: %.0f KM/H",
                          vehicles::seatName(v.type, vehicleSeat_),
                          v.cupolaOpen ? "OPEN" : "CLOSED", kmh);
        } else {
            std::snprintf(seatBuf, sizeof(seatBuf), "SEAT: %s   SPEED: %.0f KM/H",
                          vehicles::seatName(v.type, vehicleSeat_), kmh);
        }
        renderer.drawTextColored(seatBuf, x + 10.0f, y + 22.0f, 0.27f, kLabel);

        char infoBuf[160];
        glm::vec3 infoColor = kLabel;
        if (role == vehicles::SEAT_GUNNER) {
            const int ammoCount = vehicles::ammoOptionCount(v.type);
            const vehicles::AmmoOption& ammo =
                vehicles::ammoOption(v.type, v.ammoIndex);
            std::snprintf(infoBuf, sizeof(infoBuf),
                          "AMMO %d/%d: %s   [1-%d / SCROLL]",
                          v.ammoIndex + 1, ammoCount, ammo.label, ammoCount);
            infoColor = kGreen;
        } else if (role == vehicles::SEAT_COMMANDER) {
            const float aimRel = vehicles::wrapDegrees(
                camera.Yaw - v.yaw - v.turretYaw);
            if (!v.cupolaOpen) {
                std::snprintf(infoBuf, sizeof(infoBuf), "BUTTONED UP - NO MG ACCESS");
                infoColor = kLabel;
            } else if (std::abs(aimRel) > kCommanderMgMaxYaw + 0.01f) {
                std::snprintf(infoBuf, sizeof(infoBuf),
                              "MG OUT OF SWIVEL - MAX 60 DEG FROM TURRET");
                infoColor = glm::vec3(1.0f, 0.55f, 0.20f);
            } else {
                std::snprintf(infoBuf, sizeof(infoBuf),
                              "COMMANDER MG READY - LMB FIRE (SWIVEL +/-60)");
                infoColor = kGreen;
            }
        } else if (role == vehicles::SEAT_PASSENGER) {
            const char* wname = "PISTOL";
            if (currentWeapon == PRO_PISTOL) wname = "PRO PISTOL";
            else if (currentWeapon == GRENADE) wname = "FRAG GRENADE";
            else if (currentWeapon == FLASHBANG) wname = "FLASHBANG";
            else if (currentWeapon == SMOKE_GRENADE) wname = "SMOKE GRENADE";
            const int ammo = currentWeaponInstance
                                 ? currentWeaponInstance->getAmmo() : 0;
            if (infiniteAmmoMode) {
                std::snprintf(infoBuf, sizeof(infoBuf),
                              "PASSENGER WEAPON: %s  INF", wname);
            } else {
                std::snprintf(infoBuf, sizeof(infoBuf),
                              "PASSENGER WEAPON: %s  %d", wname, ammo);
            }
            infoColor = kGreen;
        } else if (role == vehicles::SEAT_DRIVER && sp.driverCanFireGun) {
            if (!v.rifleAttached) {
                std::snprintf(infoBuf, sizeof(infoBuf), "M20 RIFLE DETACHED");
            } else {
                const int ammoCount = vehicles::ammoOptionCount(v.type);
                const vehicles::AmmoOption& ammo =
                    vehicles::ammoOption(v.type, v.ammoIndex);
                std::snprintf(infoBuf, sizeof(infoBuf),
                              "AMMO %d/%d: %s   [1-%d / SCROLL]",
                              v.ammoIndex + 1, ammoCount, ammo.label, ammoCount);
                infoColor = kGreen;
            }
        } else if (vehicles::ammoOptionCount(v.type) > 0) {
            const vehicles::AmmoOption& ammo =
                vehicles::ammoOption(v.type, v.ammoIndex);
            std::snprintf(infoBuf, sizeof(infoBuf), "VEHICLE GUN: %s", ammo.label);
        } else {
            std::snprintf(infoBuf, sizeof(infoBuf), "ARMOURED TRANSPORT - NO GUN");
        }
        renderer.drawTextColored(infoBuf, x + 10.0f, y + 37.0f, 0.23f, infoColor);

        const std::string exitKey = settings::keyName(keyBindings.pickup) + " EXIT";
        std::string controls;
        if (role == vehicles::SEAT_DRIVER) {
            if (sp.driverCanFireGun && !sp.hasTurretNode) {
                controls = v.rifleAttached
                    ? "W/S THROTTLE  A/D STEER TO AIM  SPACE BRAKE  LMB FIRE  Q SEAT  " + exitKey
                    : "W/S THROTTLE  A/D STEER  SPACE BRAKE  Q SEAT  " + exitKey;
            } else if (sp.driverCanFireGun) {
                controls = "W/S THROTTLE  A/D STEER  MOUSE AIM  LMB FIRE  Q SEAT  " + exitKey;
            } else {
                controls = "W/S THROTTLE  A/D STEER  SPACE BRAKE  Q SEAT  " + exitKey;
            }
        } else if (role == vehicles::SEAT_GUNNER) {
            controls = "MOUSE AIM  LMB FIRE  Q SWITCH SEAT  " + exitKey;
        } else if (role == vehicles::SEAT_COMMANDER) {
            controls = v.cupolaOpen
                ? "MOUSE AIM  LMB MG  C CLOSE CUPOLA  Q SEAT  " + exitKey
                : "MOUSE LOOK  C OPEN CUPOLA  Q SWITCH SEAT  " + exitKey;
        } else {
            controls = "MOUSE AIM  LMB FIRE  [2] PISTOL [4/5] GRENADE  SCROLL  R RELOAD  Q SEAT  " + exitKey;
        }
        renderer.drawTextFit(controls, x + 10.0f, y + 54.0f, w - 20.0f, 0.23f);
        if (vehicles::isFSeries(v.type)) {
            const vehicles::Type nextType = vehicles::nextVariation(v.type);
            if (nextType != v.type) {
                const vehicles::Spec& next = vehicles::spec(nextType);
                renderer.drawTextColored(std::string("F  UPGRADE TO ") + next.displayName,
                                         x + 10.0f, y + 71.0f, 0.23f, kGreen);
            } else {
                renderer.drawTextColored("F  TOP VARIANT", x + 10.0f, y + 71.0f,
                                         0.23f, kLabel);
            }
        }
        if (role == vehicles::SEAT_DRIVER && !sp.driverCanFireGun &&
            vehicles::ammoOptionCount(v.type) > 0) {
            renderer.drawTextColored("DRIVER: NO WEAPON CONTROL",
                                     left + 14.0f, bottom - 124.0f, 0.24f, kLabel);
        }

        // ── Armour / module status (War Thunder / Enlisted style) ─────────
        const float mw = 254.0f, mh = 146.0f;
        const float mx = left + 14.0f;
        const float my = bottom - 80.0f - mh - 8.0f;
        panel(mx + mw * 0.5f, my + mh * 0.5f, mw, mh, kPanel);
        panel(mx + 1.0f, my + mh * 0.5f, 2.0f, mh - 16.0f, kGold * 0.7f);
        char headBuf[96];
        std::snprintf(headBuf, sizeof(headBuf), "ARMOUR F%d S%d R%d T%d  CREW %d%%",
                      static_cast<int>(sp.armorFront), static_cast<int>(sp.armorSide),
                      static_cast<int>(sp.armorRear), static_cast<int>(sp.armorTop),
                      static_cast<int>(std::max(0.0f, v.crewHealth)));
        renderer.drawTextFit(headBuf, mx + 9.0f, my + 6.0f, mw - 18.0f, 0.23f);
        for (int m = 0; m < vehicles::MODULE_COUNT; ++m) {
            const int col = m / 5;
            const int row = m % 5;
            const float lx = mx + 10.0f + col * 120.0f;
            const float ly = my + 24.0f + row * 23.0f;
            const vehicles::ModuleState& st = v.modules[static_cast<size_t>(m)];
            const float maxHp = vehicles::moduleMaxHealth(m);
            const float frac = maxHp > 0.0f ? st.health / maxHp : 0.0f;
            const glm::vec3 color = st.destroyed ? glm::vec3(0.95f, 0.22f, 0.22f)
                                   : (frac < 0.55f ? kGold : kGreen);
            renderer.drawTextColored(vehicles::moduleName(m), lx, ly, 0.19f, color);
            char hpBuf[16];
            if (st.destroyed) std::snprintf(hpBuf, sizeof(hpBuf), "X");
            else std::snprintf(hpBuf, sizeof(hpBuf), "%d",
                               static_cast<int>(std::ceil(st.health)));
            renderer.drawTextColored(hpBuf, lx + 82.0f, ly, 0.19f, color);
            panel(lx + 55.0f, ly + 13.0f, 68.0f, 3.0f, glm::vec3(0.10f, 0.11f, 0.13f));
            if (!st.destroyed && frac > 0.0f) {
                panel(lx + 55.0f + 34.0f * frac - 34.0f, ly + 13.0f,
                      68.0f * frac, 3.0f, color);
            }
        }
        if (!v.destroyed) {
            if (v.ammoDetonationTimer > 0.0f) {
                renderer.drawTextColored(
                    "AMMO RACK DETONATING - BAIL OUT (E)!",
                    mx + 10.0f, my + mh - 16.0f, 0.20f, glm::vec3(1.0f, 0.35f, 0.15f));
            } else if (v.fireTime > 0.0f) {
                renderer.drawTextColored(
                    "VEHICLE ON FIRE - FUEL TANK",
                    mx + 10.0f, my + mh - 16.0f, 0.20f, glm::vec3(1.0f, 0.55f, 0.15f));
            }
        }
    } else {
        const int nearRifle = nearestDeployedRifle(2.4f);
        const int near = nearestVehicleIndex(2.6f);
        if (nearRifle >= 0) {
            const std::string hint =
                settings::keyName(keyBindings.pickup) + "  USE M20 RIFLE";
            const float scale = 0.30f;
            const float tw = renderer.getTextWidth(hint, scale);
            renderer.drawTextColored(hint, (left + right) * 0.5f - tw * 0.5f,
                                     bottom - 72.0f, scale, kGold);
        } else if (near >= 0) {
            const vehicles::Vehicle& v = vehicleList_[near];
            const vehicles::Spec& sp = vehicles::spec(v.type);
            std::string hint = settings::keyName(keyBindings.pickup) +
                               "  ENTER " + sp.displayName;
            if (vehicles::isFSeries(v.type) &&
                vehicles::nextVariation(v.type) != v.type) hint += "    F  UPGRADE";
            if (v.type == vehicles::VESPA_150_TAP && v.rifleAttached)
                hint += "    F  DETACH M20 RIFLE";
            const float scale = 0.30f;
            const float tw = renderer.getTextWidth(hint, scale);
            renderer.drawTextColored(hint, (left + right) * 0.5f - tw * 0.5f,
                                     bottom - 72.0f, scale, kGold);
        }
    }

    if (vehicleToastTimer_ > 0.0f && !vehicleToast_.empty()) {
        const float alpha = glm::clamp(vehicleToastTimer_ / 0.5f, 0.0f, 1.0f);
        (void)alpha;
        const float scale = 0.32f;
        const float tw = renderer.getTextWidth(vehicleToast_, scale);
        renderer.drawTextColored(vehicleToast_, (left + right) * 0.5f - tw * 0.5f,
                                 top + 102.0f, scale, kGreen);
    }
}


int Game::debugVehicleCount() const { return vehicleCount_; }

float Game::debugVehicleModuleHealth(int vehicle, int module) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return -1.0f;
    if (module < 0 || module >= vehicles::MODULE_COUNT) return -1.0f;
    return vehicleList_[vehicle].modules[static_cast<size_t>(module)].health;
}

float Game::debugVehicleCrewHealth(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return -1.0f;
    return vehicleList_[vehicle].crewHealth;
}

void Game::debugDamageVehicleForTest(int vehicle, float damage, ammo::Type ammo,
                                     int side) {
    if (vehicle < 0 || vehicle >= vehicleCount_) return;
    const vehicles::Vehicle& v = vehicleList_[vehicle];
    const vehicles::Spec& sp = vehicles::spec(v.type);
    glm::vec3 localHit(0.0f, sp.height * 0.35f, 0.0f);
    glm::vec3 localDir(0.0f, 0.0f, -1.0f);
    switch (side) {
        case 0: localHit.z = sp.halfLength; localDir = {0.0f, 0.0f, -1.0f}; break; // front
        case 1: localHit.x = sp.halfWidth; localDir = {-1.0f, 0.0f, 0.0f}; break; // right
        case 2: localHit.z = -sp.halfLength; localDir = {0.0f, 0.0f, 1.0f}; break; // rear
        case 3: localHit.x = -sp.halfWidth; localDir = {1.0f, 0.0f, 0.0f}; break; // left
        default: localHit.y = sp.height; localDir = {0.0f, -1.0f, 0.0f}; break;
    }
    const glm::mat4 root = vehicles::transform(v.position, v.yaw);
    const glm::vec3 hit = glm::vec3(root * glm::vec4(localHit, 1.0f));
    const glm::vec3 dirWorld = glm::vec3(root * glm::vec4(localDir, 0.0f));
    const glm::vec3 source = hit - dirWorld * 2.0f;
    applyVehicleDamage(vehicle, damage, ammo, source, hit, dirWorld, false, 4);
}

int Game::debugVehicleType(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return -1;
    return static_cast<int>(vehicleList_[vehicle].type);
}

int Game::debugVehicleAmmoIndex(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return -1;
    return vehicleList_[vehicle].ammoIndex;
}

float Game::debugVehicleTurretYaw(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return 0.0f;
    return vehicleList_[vehicle].turretYaw;
}

glm::vec3 Game::debugVehiclePosition(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return glm::vec3(0.0f);
    return vehicleList_[vehicle].position;
}

float Game::debugVehicleYaw(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return 0.0f;
    return vehicleList_[vehicle].yaw;
}

int Game::debugActiveVehicleIndex() const { return activeVehicle_; }

bool Game::debugFireVehicleWeaponForTest() { return fireVehicleWeapon(); }

bool Game::debugVehicleRifleAttached(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return false;
    return vehicleList_[vehicle].rifleAttached;
}

bool Game::debugVehicleHasRemoteOccupant(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return false;
    return vehicleHasRemoteOccupant(vehicleList_[vehicle]);
}

bool Game::debugRemoteIdInVehicle(uint32_t id) const {
    return remoteIdInVehicle(id);
}

int Game::debugDeployedRifleCount() const {
    int count = 0;
    for (const DeployedRifle& r : deployedRifles_) {
        if (r.active) ++count;
    }
    return count;
}

glm::vec3 Game::debugDeployedRiflePosition(int index) const {
    if (index < 0 || index >= kMaxDeployedRifles ||
        !deployedRifles_[index].active) {
        return glm::vec3(0.0f);
    }
    return deployedRifles_[index].groundPos;
}

bool Game::debugFireDeployedRifleForTest() { return fireDeployedRifle(); }

bool Game::debugDeployRifleFromVehicleForTest(int vehicle) {
    return deployRifleFromVehicle(vehicle);
}

bool Game::debugVehicleCupolaOpen(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return false;
    return vehicleList_[vehicle].cupolaOpen;
}

float Game::debugVehicleCommanderMgYaw(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return 0.0f;
    return vehicleList_[vehicle].commanderMgYaw;
}

glm::vec3 Game::debugVehicleCommanderMgMuzzle(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return glm::vec3(0.0f);
    const vehicles::Vehicle& v = vehicleList_[vehicle];
    return commanderMgMuzzleWorld(v, vehicles::spec(v.type));
}

int Game::debugVehicleSeatCount(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return 0;
    return vehicles::seatCount(vehicleList_[vehicle].type);
}

float Game::debugVehicleSpeed(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return 0.0f;
    return vehicleList_[vehicle].speed;
}

float Game::debugVehicleRecoilKick(int vehicle) const {
    if (vehicle < 0 || vehicle >= vehicleCount_) return 0.0f;
    return vehicleList_[vehicle].recoilKick;
}

bool Game::debugFireCommanderMgForTest() { return fireCommanderMg(); }

bool Game::debugFirePassengerWeaponForTest() { return firePassengerWeapon(); }

bool Game::debugLastProjectileForTest(glm::vec3& position, glm::vec3& velocity,
                                      int& type, int& ammoType) const {
    if (lastCreatedProjectile_ < 0) return false;
    const auto& p = projectiles[lastCreatedProjectile_];
    if (!p.active) return false;
    position = p.position;
    velocity = p.velocity;
    type = p.type;
    ammoType = static_cast<int>(p.ammoType);
    return true;
}
