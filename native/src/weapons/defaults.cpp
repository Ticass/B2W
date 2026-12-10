#include "weapons/weapon.h"

#include <algorithm>
#include <array>

namespace w2b::weapons
{
    namespace
    {
        void SetField(Weapon& weapon, std::string_view key, const Json& source, std::string_view target,
                      std::string_view reason)
        {
            weapon.fields[key] = target;
            weapon.translations[key] = {{"source", source}, {"target", target}, {"reason", reason}};
        }

        void SetOverlayAndKick(Weapon& weapon, const InfoFields& source, const Schema& t6)
        {
            if (!Field(weapon.fields, "adsOverlayShader").empty() && !source.Has("adsOverlayAlphaScale") &&
                t6.contains("adsOverlayAlphaScale"))
                SetField(weapon, "adsOverlayAlphaScale", nullptr, "1",
                         "T6-only overlay alpha scale; WaW draws the scope overlay opaque");
            constexpr std::array<std::string_view, 8> kick{
                "adsViewKickPitchMin", "adsViewKickPitchMax", "adsViewKickYawMin", "adsViewKickYawMax",
                "hipViewKickPitchMin", "hipViewKickPitchMax", "hipViewKickYawMin", "hipViewKickYawMax"};
            if (std::ranges::any_of(kick, [&](auto key) { return NumericField(source, key) != 0; }))
                for (const std::string_view key : {"adsViewKickCenterDuckedScale", "adsViewKickCenterProneScale"})
                    if (!source.Has(key) && t6.contains(key))
                        SetField(weapon, key, nullptr, "1",
                                 "T6-only stance scale on view-kick recentering; WaW recentres unscaled");
        }

        void SetOffhand(Weapon& weapon, const InfoFields& source)
        {
            if (source.Has("offhandSlot"))
                return;
            const auto& offhand = Field(source, "offhandClass");
            std::string_view slot;
            if (offhand == "Frag Grenade")
                slot = "Lethal grenade";
            if (offhand == "Smoke Grenade" || offhand == "Flash Grenade")
                slot = "Tactical grenade";
            if (!slot.empty())
                SetField(weapon, "offhandSlot", offhand, slot, "T4 offhand class -> T6 required inventory slot");
        }

        void SetProjectileDamage(Weapon& weapon, const InfoFields& source, const Schema& t6)
        {
            const auto& type = Field(source, "weaponType");
            if (type != "projectile" && type != "grenade")
                return;
            std::vector<std::string_view> locations;
            for (const auto& [key, value] : source)
                if (key.starts_with("loc") && Field(t6, key) == "CSPFT_FLOAT")
                    locations.push_back(key);
            if (locations.empty() || !std::ranges::all_of(locations, [&](auto key)
                { return NumericField(source, key) == 0; }))
                return;
            for (const auto key : locations)
                weapon.fields[key] = "1";
            weapon.translations["loc*"] = {{"source", "0"}, {"target", "1"},
                {"reason", "WaW ignores hit-location multipliers on projectiles/grenades; T6 applies them"}};
        }

        // T4 has no melee slot (t4sp.exe has no meleeWeapon player field, no useAsMelee):
        // every weapon melees with its own meleeAnim, meleeDamage and meleeTime. T6
        // melees with the held weapon only when it melees itself (t6zm.exe sub_5B1670:
        // bayonet or useAsMelee), else with ps->meleeWeapon (sub_94FAD0, sub_94B970),
        // which only a weapon of inventoryType melee fills (sub_5C2B60); an empty slot
        // has no meleeDamage, so melee never starts.
        void SetHeldMelee(Weapon& weapon, const InfoFields& source)
        {
            if (source.Has("useAsMelee"))
                return;
            const auto& animation = Field(source, "meleeAnim");
            const bool ownMelee = !animation.empty() && animation != Field(source, "idleAnim") &&
                                  animation != Field(source, "emptyIdleAnim") && NumericField(source, "meleeDamage") > 0;
            if (ownMelee)
                SetField(weapon, "useAsMelee", "meleeAnim + meleeDamage", "1",
                         "T4 melees with the held weapon; T6 does only with useAsMelee");
            else
                weapon.translations["useAsMelee"] = {{"source", "no meleeAnim or meleeDamage"}, {"target", nullptr},
                                                     {"reason", "no melee data of its own: T6 melees with it only through a melee-slot weapon"}};
        }

        void SetProjectileImpact(Weapon& weapon, const InfoFields& source)
        {
            if (Field(source, "weaponType") != "projectile")
                return;
            const auto& impact = Field(source, "impactType");
            const bool explosion = !Field(source, "projExplosionEffect").empty();
            if (impact == "tank_shell" && !explosion)
                SetField(weapon, "impactType", impact, "none",
                         "T4 projectile without explosion FX; T6 shell impact table adds one");
            if (impact.starts_with("bullet_") && explosion)
                SetField(weapon, "impactType", impact, "none",
                         "projectile carries its authored explosion; suppress additional T6 bullet impact table");
        }
    }

    void ApplyWeaponDefaults(Weapon& weapon, const InfoFields& source, const Schema& t6)
    {
        SetOverlayAndKick(weapon, source, t6);
        SetOffhand(weapon, source);
        SetProjectileDamage(weapon, source, t6);
        SetHeldMelee(weapon, source);
        SetProjectileImpact(weapon, source);
    }
}
