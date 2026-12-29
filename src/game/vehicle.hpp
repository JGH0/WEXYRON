/**
 * @file vehicle.hpp
 * @brief Drivable free-play vehicles: specs, seat roles and runtime state.
 */
#ifndef WEXYRON_VEHICLE_HPP
#define WEXYRON_VEHICLE_HPP

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include "ammo.hpp"

namespace vehicles {

enum Type {
    F_IC = 0,      ///< F-series base infantry carrier (upgrade step 1)
    F_UC = 1,      ///< F-series utility / command variant (upgrade step 2)
    F_AT = 2,      ///< F-series anti-tank variant (upgrade step 3)
    SISU_GTP = 3,  ///< Sisu GTP 4x4 armored vehicle
    CENTAURO_2 = 4,///< Centauro 2 (P) tank destroyer
    VESPA_150_TAP = 5, ///< Vespa scooter with a driver-operated M20 rifle
    TYPE_COUNT = 6
};

constexpr int kMaxActive = 8;
constexpr int kMaxSeats = 5;

/// What a seat lets the local occupant do.
enum SeatRole {
    SEAT_DRIVER = 0,
    SEAT_GUNNER,
    SEAT_COMMANDER,
    SEAT_PASSENGER
};

/// Static description of one vehicle model and its driving/weapon balance.
struct Spec {
    const char* id;          ///< map-file identifier ("f_ic", "sisu_gtp", ...)
    const char* displayName;
    const char* modelPath;
    const char* interiorPath; ///< optional separate cockpit model (Centauro)
    float halfWidth;         ///< collision half width (local X)
    float halfLength;        ///< collision half length (local Z)
    float height;            ///< collision height
    float wheelRadius;
    float maxForwardSpeed;
    float maxReverseSpeed;
    float acceleration;
    float brakeDeceleration;
    float rollingDrag;
    float maxSteerDeg;       ///< front wheel visual steering angle
    float turnRateDeg;       ///< vehicle yaw rate at turning speed
    float minTurnSpeed;      ///< speed where turning reaches full rate
    glm::vec3 driverEye;     ///< local eye position in driver seat
    glm::vec3 gunnerEye;     ///< local eye position in gunner seat
    float exitOffsetX;       ///< local side offset for exiting the vehicle
    bool separateInterior;   ///< hide exterior shell when the local player sits inside
    bool hasTurretNode;      ///< model has a "turret" node to rotate
    glm::vec3 turretPivot;   ///< local turret ring pivot (for barrel placement)
    glm::vec3 muzzleLocal;   ///< local barrel muzzle at rest (turret yaw 0)
    float gunCooldown;
    float gunProjectileSpeed;
    float gunProjectileLife;
    int gunProjectileType;   ///< projectile type index (0 bullet, 5 rocket/cannon)
    float gunSpread;
    bool gunAutomatic;
    float muzzleForward;     ///< distance ahead of camera for the muzzle spawn
    /// Armour thickness in penetration units (0..100; compare with
    /// ammo::spec(type).penetration * 100).
    float armorFront;
    float armorSide;
    float armorRear;
    float armorTop;
    ammo::Type gunAmmo;      ///< round fired by the vehicle weapon
    // ── Commander cupola MG (optional secondary machine gun) ─────────────
    bool hasCupolaMg = false;
    glm::vec3 commanderEyeClosed{0.0f}; ///< buttoned-up periscope eye (turret rest pose)
    glm::vec3 commanderEyeOpen{0.0f};   ///< exposed cupola eye (turret rest pose)
    glm::vec3 commanderMgPivot{0.0f};   ///< pintle pivot (turret rest pose)
    glm::vec3 commanderMgMuzzle{0.0f};  ///< muzzle tip (turret rest pose)
    // ── Driver-operated vehicle gun + recoil ─────────────────────────────
    bool driverCanFireGun = false;  ///< driver may aim/fire the vehicle gun
    float gunRecoilPushback = 0.0f; ///< rearward speed impulse (m/s)
    float gunRecoilPitchDeg = 0.0f; ///< camera kick up per shot (degrees)
    float gunRecoilYawDeg = 0.0f;   ///< random horizontal camera kick (degrees)
    float gunRecoilTravel = 0.0f;   ///< visual gun-node travel (metres)
};

/// One selectable vehicle gun round.
struct AmmoOption {
    ammo::Type type;
    const char* label;
};

int ammoOptionCount(Type type);
const AmmoOption& ammoOption(Type type, int index);

/// Destructible vehicle modules (War Thunder / Enlisted style).
enum ModuleId {
    MODULE_ENGINE = 0,
    MODULE_TRANSMISSION,
    MODULE_TRACK_LEFT,
    MODULE_TRACK_RIGHT,
    MODULE_DRIVER,
    MODULE_GUN_BREECH,
    MODULE_TURRET_RING,
    MODULE_AMMO_RACK,
    MODULE_FUEL_TANK,
    MODULE_OPTICS,
    MODULE_COUNT
};

const char* moduleName(int module);
float moduleMaxHealth(int module);

struct ModuleState {
    float health = 100.0f;
    bool destroyed = false;
};

const Spec& spec(Type type);
int typeFromId(const std::string& id);
bool isFSeries(Type type);
Type nextVariation(Type type);
int seatCount(Type type);
SeatRole seatRole(Type type, int seat);
int commanderSeatIndex(Type type);
const char* seatName(Type type, int seat);
glm::vec3 seatEye(Type type, const Spec& spec, int seat, bool cupolaOpen = false);

/// One placed vehicle in the current match.
struct Vehicle {
    Type type = F_IC;
    bool active = false;
    glm::vec3 position{0.0f};  ///< bottom-centre position on the ground
    float yaw = 0.0f;          ///< camera-yaw convention, +Z local forward
    float speed = 0.0f;        ///< signed m/s along local forward
    float steer = 0.0f;        ///< smoothed -1..1 steering input
    float wheelSpin = 0.0f;    ///< accumulated wheel rotation (radians)
    float turretYaw = 0.0f;    ///< relative turret yaw (degrees)
    float fireCooldown = 0.0f;
    glm::vec3 spawnPosition{0.0f};
    float spawnYaw = 0.0f;
    // ── Damage / modules ──────────────────────────────────────────────────
    std::array<ModuleState, MODULE_COUNT> modules{};
    float crewHealth = 100.0f;
    bool destroyed = false;
    float fireTime = 0.0f;          ///< burning fuel tank: seconds left
    float ammoDetonationTimer = 0.0f; ///< ammo rack cook-off countdown
    int ammoIndex = 0;              ///< selected gun ammunition option
    bool cupolaOpen = false;        ///< commander cupola hatch state
    float commanderMgYaw = 0.0f;    ///< commander MG yaw relative to the turret
    float commanderMgCooldown = 0.0f;
    float recoilKick = 0.0f;        ///< decaying 1 -> 0 weapon recoil impulse
    float recoilYawDir = 0.0f;      ///< random +/-1 direction for recoil yaw
    bool rifleAttached = true;      ///< Vespa: M20 rifle still mounted
    /// Remote player ids occupying each seat (multiplayer). Local occupancy is
    /// tracked by Game::activeVehicle_/vehicleSeat_ instead.
    std::array<uint32_t, kMaxSeats> remoteOccupants{};
    void resetModules();
};

inline void Vehicle::resetModules() {
    for (int i = 0; i < MODULE_COUNT; ++i) {
        modules[static_cast<size_t>(i)].health = moduleMaxHealth(i);
        modules[static_cast<size_t>(i)].destroyed = false;
    }
    crewHealth = 100.0f;
    destroyed = false;
    fireTime = 0.0f;
    ammoDetonationTimer = 0.0f;
    ammoIndex = 0;
    cupolaOpen = false;
    commanderMgYaw = 0.0f;
    commanderMgCooldown = 0.0f;
    recoilKick = 0.0f;
    recoilYawDir = 0.0f;
    rifleAttached = true;
    remoteOccupants.fill(0);
}

/// Local +Z-forward transform matching the player/camera yaw convention.
inline glm::mat4 transform(const glm::vec3& position, float yawDeg) {
    const float yaw = glm::radians(yawDeg);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    glm::mat4 root(1.0f);
    // local +X = left of forward, local +Z = forward, +Y = up (det +1).
    root[0] = glm::vec4(sy, 0.0f, -cy, 0.0f);
    root[1] = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
    root[2] = glm::vec4(cy, 0.0f, sy, 0.0f);
    root[3] = glm::vec4(position, 1.0f);
    return root;
}

inline glm::vec3 localToWorld(const glm::vec3& position, float yawDeg,
                              const glm::vec3& local) {
    return glm::vec3(transform(position, yawDeg) * glm::vec4(local, 1.0f));
}

inline glm::vec3 forwardDir(float yawDeg) {
    const float yaw = glm::radians(yawDeg);
    return glm::vec3(std::cos(yaw), 0.0f, std::sin(yaw));
}

inline float wrapDegrees(float deg) {
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

} // namespace vehicles

#endif // WEXYRON_VEHICLE_HPP
