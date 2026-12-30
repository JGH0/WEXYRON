#ifndef WEAPON_HPP
#define WEAPON_HPP

#include <glm/glm.hpp>
#include <algorithm>
#include "../game/ammo.hpp"
#include "../game/weapon_defs.hpp"

// Forward declaration
class Game;

/**
 * @brief Base weapon class for all weapon types
 */
class Weapon {
public:
    enum WeaponType {
        PISTOL,
        PUMP_SHOTGUN,
        SNIPER,
        GRENADE,
        FLASHBANG,
        KNIFE,           ///< melee slot: always-owned starter knife
        BATTLE_AXE,      ///< melee slot: bought heavy axe
        MACE,            ///< melee slot: bought heavy mace
        LUNGE_MINE,      ///< melee slot: one-use forward blast
        PRO_PISTOL,      ///< sidearm: semi-automatic pistol (one shot per click)
        RPG,             ///< primary: rocket launcher, explodes on impact
        GATLING_GUN,     ///< primary: rapid-fire minigun
        AP_MINE,         ///< grenade slot: anti-personnel mine (placed)
        SMOKE_GRENADE,   ///< grenade slot: smoke screen (vision denial)
        FLAMETHROWER,    ///< primary: continuous burning fuel jet
        SHIELD,          ///< melee slot: riot shield with viewport + upgrades
        GRENADE_LAUNCHER ///< primary: launches impact / timed bouncing grenades
    };

    /// Weapon categories. The player carries at most one PRIMARY, one SIDEARM,
    /// one MELEE and up to two distinct GRENADE types (slots 4 and 5). This is
    /// the single source of truth for slot behaviour (switching, selling,
    /// dropping, buying and the HUD all go through slotOf()).
    enum Slot {
        SLOT_PRIMARY = 0,
        SLOT_SIDEARM = 1,
        SLOT_MELEE   = 2,
        SLOT_GRENADE = 3,
        SLOT_COUNT   = 4
    };

    /// Which slot a weapon type lives in.
    static Slot slotOf(WeaponType weapon) {
        switch (weapon) {
            case PISTOL:
            case PRO_PISTOL:   return SLOT_SIDEARM;
            case KNIFE:
            case BATTLE_AXE:
            case MACE:
            case LUNGE_MINE:
            case SHIELD:       return SLOT_MELEE;
            case GRENADE:
            case FLASHBANG:
            case AP_MINE:
            case SMOKE_GRENADE: return SLOT_GRENADE;
            case PUMP_SHOTGUN:
            case SNIPER:
            case RPG:
            case GATLING_GUN:
            case FLAMETHROWER:
            case GRENADE_LAUNCHER:
            default:           return SLOT_PRIMARY;
        }
    }
    /// True for the grenade-type throwables (HE / Flashbang / AP Mine / Smoke).
    static bool isGrenadeType(WeaponType weapon) {
        return weapon == GRENADE || weapon == FLASHBANG ||
               weapon == AP_MINE || weapon == SMOKE_GRENADE;
    }
    /// True for the one-use forward-blast lunge mine (a melee weapon).
    static bool isLungeMine(WeaponType weapon) { return weapon == LUNGE_MINE; }

protected:
    WeaponType type;
    float cooldown;
    int ammo;
    /// Ammo a fresh round / respawn starts with (see refill()).
    int initialAmmo;
    bool infiniteAmmo;
    float cooldownTimer;
    /// Round loaded in this weapon. Melee weapons ignore it; grenades keep the
    /// field only so every weapon has the same interface.
    ammo::Type ammoType = ammo::FMJ;
    /// Bought upgrades for this weapon (weapon_defs::Upgrade bitmask).
    uint16_t upgrades = weapon_defs::UPG_NONE;
    /// Rounds in the magazine (0 for melee/throwables: `ammo` is the count).
    int magazine = 0;
    /// Spare rounds carried outside the magazine.
    int reserveAmmo = 0;
    /// Magazine swap in progress: the trigger is blocked until it finishes.
    bool reloading = false;
    float reloadTimer = 0.0f;
    /// Full length of the swap in progress (seconds). Stored so a mid-swap
    /// upgrade cannot make the progress jump; 0 when not reloading.
    float reloadTotal = 0.0f;
    /// Role passives: Marksman reloads faster; Assaulter carries more reserve.
    float reloadSpeedScale_ = 1.0f;
    float reserveCapacityScale_ = 1.0f;

public:
    Weapon(WeaponType type, float cooldown, int ammo, bool infiniteAmmo = false);
    virtual ~Weapon() = default;
    
    virtual bool canShoot() const;
    virtual void shoot(Game* game) = 0;
    /// Secondary attack (right mouse while a melee weapon is held).
    virtual void altAttack(Game* game) {}
    virtual void updateCooldown(float deltaTime);
    /// Start a magazine swap when the magazine is not full and rounds remain.
    virtual void reload();
    /// Abort a swap in progress (weapon switch / manual cancel). The rounds
    /// already inserted stay, the remaining ones are not loaded.
    void cancelReload() {
        reloading = false;
        reloadTimer = 0.0f;
        reloadTotal = 0.0f;
    }
    
    WeaponType getType() const { return type; }
    float getCooldown() const { return cooldown; }
    int getAmmo() const { return ammo; }
    int getInitialAmmo() const { return initialAmmo; }
    int getReserveAmmo() const { return reserveAmmo; }
    bool isReloading() const { return reloading; }
    bool isFirearm() const {
        return type == PISTOL || type == PRO_PISTOL || type == PUMP_SHOTGUN ||
               type == SNIPER || type == RPG || type == GATLING_GUN ||
               type == FLAMETHROWER || type == GRENADE_LAUNCHER;
    }
    float reloadSeconds() const {
        return weapon_defs::reloadSeconds(static_cast<int>(type));
    }
    /// Full magazine-swap time for the fitted magazine. A larger magazine
    /// takes longer to change: drums are slowest, extended mags a little
    /// slower than the standard box. The pump shotgun reloads one shell at a
    /// time, so its value is the time to insert a single shell.
    float reloadDuration() const {
        if (type == PUMP_SHOTGUN) return 0.55f * reloadSpeedScale_;
        float seconds = reloadSeconds();
        if (hasUpgrade(weapon_defs::UPG_DRUM_MAG)) seconds *= 1.35f;
        else if (hasUpgrade(weapon_defs::UPG_EXTENDED_MAG)) seconds *= 1.15f;
        return seconds * reloadSpeedScale_;
    }
    void setReloadSpeedScale(float scale) {
        reloadSpeedScale_ = std::max(0.1f, scale);
    }
    void setReserveCapacityScale(float scale) {
        reserveCapacityScale_ = std::max(0.1f, scale);
        if (reserveAmmo > reserveCapacity()) reserveAmmo = reserveCapacity();
    }
    /// Swap progress in 0..1 (0 when not reloading). Drives the HUD bar and
    /// the magazine animation in the viewmodel.
    float reloadProgress() const {
        if (!reloading || reloadTotal <= 0.0f) return 0.0f;
        return std::max(0.0f, std::min(1.0f, 1.0f - reloadTimer / reloadTotal));
    }
    bool isInfiniteAmmo() const { return infiniteAmmo; }
    void setInfiniteAmmo(bool val) { infiniteAmmo = val; }
    ammo::Type getAmmoType() const { return ammoType; }
    void setAmmoType(ammo::Type type) { ammoType = ammo::valid(type) ? type : ammo::FMJ; }

    /// Magazine capacity after upgrades. A drum mag doubles it (+100%), an
    /// extended mag adds half (+50%); the two are mutually exclusive, but if
    /// an old save somehow has both the drum wins. For melee and throwables
    /// this is the carried count.
    int capacity() const {
        int cap = magazine > 0 ? magazine : initialAmmo;
        if (hasUpgrade(weapon_defs::UPG_DRUM_MAG)) cap *= 2;
        else if (hasUpgrade(weapon_defs::UPG_EXTENDED_MAG)) cap += cap / 2;
        return cap;
    }
    /// Rounds carried outside the magazine (0 for non-firearms).
    int reserveCapacity() const {
        return magazine > 0
                   ? static_cast<int>(static_cast<float>(magazine * 3) *
                                      reserveCapacityScale_)
                   : 0;
    }
    bool hasUpgrade(uint16_t upgrade) const { return (upgrades & upgrade) != 0; }
    void setUpgrades(uint16_t mask) {
        upgrades = mask;
        if (ammo > capacity()) ammo = capacity();
        if (reserveAmmo > reserveCapacity()) reserveAmmo = reserveCapacity();
    }
    uint16_t getUpgrades() const { return upgrades; }
    /// Recoil control shortens the follow-up delay.
    float cooldownScale() const {
        return hasUpgrade(weapon_defs::UPG_RECOIL) ? 0.8f : 1.0f;
    }
    float effectiveCooldown() const { return cooldown * cooldownScale(); }
    /// Laser sight tightens pellet / gatling spread.
    float spreadScale() const {
        return hasUpgrade(weapon_defs::UPG_LASER) ? 0.55f : 1.0f;
    }
    /// Scope / stock reduces the visual camera kick per shot.
    float recoilScale() const {
        return hasUpgrade(weapon_defs::UPG_SCOPE) ? 0.55f : 1.0f;
    }

    /// Restore the ammo a fresh round starts with (respecting upgrades).
    void refill() {
        ammo = capacity();
        reserveAmmo = reserveCapacity();
        reloading = false;
        reloadTimer = 0.0f;
        reloadTotal = 0.0f;
    }
    /// Replace the current count (buying / resetting an owned grenade).
    void setAmmo(int count) {
        ammo = std::max(0, std::min(count, capacity()));
    }
    /// Add spare rounds / fuel / charges from a dropped ammo pickup.
    /// Returns how many units were actually taken (0 when already full).
    int addReserveAmmo(int rounds) {
        if (rounds <= 0) return 0;
        if (isFirearm() && magazine > 0) {
            const int before = reserveAmmo;
            reserveAmmo = std::min(reserveCapacity(), reserveAmmo + rounds);
            return reserveAmmo - before;
        }
        const int before = ammo;
        ammo = std::min(capacity(), ammo + rounds);
        return ammo - before;
    }
    /// Test helper: set spare rounds directly (clamped to capacity).
    void setReserveAmmoForTest(int reserve) {
        reserveAmmo = std::max(0, std::min(reserve, reserveCapacity()));
    }
    /// Force at least `seconds` of cycling before the next shot (bolt rack).
    void startCycle(float seconds) {
        if (seconds > cooldownTimer) cooldownTimer = seconds;
    }
};

/**
 * @brief Pistol weapon implementation
 */
class Pistol : public Weapon {
public:
    Pistol(bool infiniteAmmo = false);
    void shoot(Game* game) override;
};

/**
 * @brief Pro pistol: a bought sidearm with pistol bullets.
 *
 * Semi-automatic: every left click fires exactly one round. There is no
 * automatic fire while the button is held and no rate limit beyond the
 * player's clicking speed. Ammo, projectile type and damage match the
 * starter pistol.
 */
class ProPistol : public Weapon {
public:
    ProPistol(bool infiniteAmmo = false);
    void shoot(Game* game) override;
};

/**
 * @brief Pump Shotgun weapon implementation  
 */
class PumpShotgun : public Weapon {
public:
    PumpShotgun(bool infiniteAmmo = false);
    bool canShoot() const override;
    void reload() override;
    void updateCooldown(float deltaTime) override;
    void shoot(Game* game) override;
};

/**
 * @brief Bolt-action sniper rifle with a right-mouse scope (scope handled by Game)
 */
class Sniper : public Weapon {
public:
    Sniper(bool infiniteAmmo = false);
    void shoot(Game* game) override;
};

/**
 * @brief Grenade weapon implementation
 */
class Grenade : public Weapon {
public:
    /// Hand grenades are time-fused: they bounce off walls, slide on the
    /// floor and detonate when the fuse burns out.
    static constexpr float kFuseSeconds = 4.5f;
    Grenade(int count = 3, bool infiniteAmmo = false);
    void shoot(Game* game) override;
};

/**
 * @brief Flashbang weapon implementation
 */
class Flashbang : public Weapon {
public:
    /// Thrown flashbangs are time-fused and bounce/slide like HE grenades.
    static constexpr float kFuseSeconds = 2.5f;
    Flashbang(int count = 2, bool infiniteAmmo = false);
    void shoot(Game* game) override;
};

/**
 * @brief Grenade launcher (primary weapon).
 *
 * Launches time-fused grenades that bounce off walls and slide on the floor
 * before detonating. It is visually distinct from the RPG rocket launcher.
 */
class GrenadeLauncher : public Weapon {
public:
    static constexpr float kImpactVelocity = 58.0f;
    static constexpr float kTimedVelocity = 52.0f;
    static constexpr float kTimedFuseSeconds = 2.5f;
    GrenadeLauncher();
    void shoot(Game* game) override;
    void altAttack(Game* game) override;
};

/**
 * @brief Smoke grenade: creates a vision-blocking cloud on impact.
 *
 * The cloud is simulated by Game (see SmokeCloud) so bullets can carve
 * temporary holes and explosions can push it around.
 */
class SmokeGrenade : public Weapon {
public:
    /// Short-fused smoke canister: bounces / slides, then pops its cloud.
    static constexpr float kFuseSeconds = 1.5f;
    SmokeGrenade(int count = 2, bool infiniteAmmo = false);
    void shoot(Game* game) override;
};

/**
 * @brief Plain close-range knife (melee slot).
 *
 * The melee slot is meant to hold several purchasable melee weapons later;
 * this is the always-owned starter knife. Left mouse slashes quickly, the
 * scope/right-mouse binding performs a slower, harder stab.
 */
class Knife : public Weapon {
public:
    /// Left-click slash: quick, moderate damage.
    static constexpr float kSlashCooldown = 0.55f;
    /// Right-click stab: slower recovery, much higher damage.
    static constexpr float kStabCooldown = 1.15f;

    Knife();
    bool canShoot() const override;
    void shoot(Game* game) override;
    /// Slower, higher-damage stab (right mouse while the knife is held).
    void altAttack(Game* game) override;
};

/// Heavy battle axe: slow swings, high damage.
class BattleAxe : public Weapon {
public:
    static constexpr float kSwingCooldown = 0.95f;
    static constexpr float kHeavyCooldown = 1.6f;

    BattleAxe();
    bool canShoot() const override;
    void shoot(Game* game) override;
    void altAttack(Game* game) override;
};

/// Heavy mace: slow blunt swings.
class Mace : public Weapon {
public:
    static constexpr float kSwingCooldown = 0.85f;
    static constexpr float kHeavyCooldown = 1.5f;

    Mace();
    bool canShoot() const override;
    void shoot(Game* game) override;
    void altAttack(Game* game) override;
};

/// One-use lunge mine: detonates forward and hurts the user a little.
class LungeMine : public Weapon {
public:
    LungeMine();
    bool canShoot() const override;
    void shoot(Game* game) override;
    void altAttack(Game* game) override;
};

/// Riot shield (melee slot).
///
/// Without upgrades, left click kicks/strikes with the shield (15 damage, or
/// 50 with spikes) and right click performs an alternate bash. The Sidearm
/// Carrier upgrade makes left click fire the carried sidearm instead (falling
/// back to a bash only when the sidearm is completely out of ammunition). The
/// Flash Stripes upgrade makes right click trigger the flash instead of a
/// bash. Protection (including the bullet-resistant window) is resolved by
/// Game when the player is hit or fires.
class RiotShield : public Weapon {
public:
    static constexpr float kKickCooldown = 0.75f;
    static constexpr float kFlashCooldown = 4.0f;

    RiotShield();
    bool canShoot() const override;
    void shoot(Game* game) override;
    void altAttack(Game* game) override;
};

/**
 * @brief Rocket-powered RPG launcher (primary weapon).
 *
 * Fires a rocket projectile (type 5) that explodes on impact
 * (map collision, world boundary, or enemy hit).
 */
class Rpg : public Weapon {
public:
    Rpg();
    void shoot(Game* game) override;
};

/**
 * @brief Rapid-fire minigun / gatling gun (primary weapon).
 *
 * Holding fire spins the barrel cluster up (a short spool delay), then fires
 * individual rounds rapidly for as long as the trigger is held. Releasing the
 * trigger lets the barrels wind down. Ammo, not pellets, gates each round.
 */
class GatlingGun : public Weapon {
public:
    /// Seconds the barrels take to reach full spin before the first round.
    static constexpr float kSpinUpTime = 0.5f;
    /// Seconds the barrels take to wind down after releasing the trigger.
    static constexpr float kSpinDownTime = 0.6f;
    /// Seconds between individual rounds once fully spun up.
    static constexpr float kRoundInterval = 0.06f;

    GatlingGun();
    void shoot(Game* game) override;
    /// Advance the spin state; `triggerHeld` keeps the barrels spinning.
    void updateSpin(float deltaTime, bool triggerHeld);
    /// Snap the barrels back to rest (weapon switched away / release).
    void resetSpin() { spin_ = 0.0f; roundTimer_ = 0.0f; }
    /// 0..1 barrel spin amount (drives the spinning viewmodel + fire rate).
    float getSpin() const { return spin_; }
    /// True once the barrels are spun up enough to actually fire.
    bool isSpunUp() const { return spin_ >= 1.0f; }

private:
    float spin_ = 0.0f;         ///< 0..1 current spin
    float roundTimer_ = 0.0f;   ///< time since the last round
};

/**
 * @brief Anti-personnel mine: a grenade-type weapon placed on the map.
 *
 * Selecting it switches the grenade slot to the AP mine; pressing the
 * grenade key cycles the grenade-type selection between HE, Flashbang
 * and AP Mine.
 */
class AntiPersonnelMine : public Weapon {
public:
    AntiPersonnelMine();
    bool canShoot() const override;
    void shoot(Game* game) override;
    void altAttack(Game* game) override;
};

/**
 * @brief Primary flamethrower: continuous pressurized fuel jet.
 *
 * Holding the trigger emits short-lived burning fuel puffs (physics and
 * damage live in Game, see src/game/flamethrower.hpp). Fuel drains one unit
 * per emission and the stream burns targets and leaves fire on surfaces.
 */
class Flamethrower : public Weapon {
public:
    Flamethrower(bool infiniteAmmo = false);
    void shoot(Game* game) override;
};

#endif
