// recipe_layout.h - GENERATED FILE, DO NOT EDIT.
//
// Produced by Subnautica2_Loader/tools/pdb_layout.py --emit from the
// game's shipped PDB. Re-run after a game update:
//
//     python tools/pdb_layout.py --emit src/recipe_layout.h \
//         UUWECraftingRecipe FCraftingRecipeOutput FCraftingRecipeRequirement
#pragma once

#include <cstdint>

namespace sn2kube::layout {

// UUWECraftingRecipe size=320
namespace UUWECraftingRecipe {
constexpr std::uint32_t Size = 320;
constexpr std::uint32_t Name = 0x70;
constexpr std::uint32_t Description = 0x80;
constexpr std::uint32_t Thumbnail = 0x90;
constexpr std::uint32_t TriggeredDialogue = 0xB8;
constexpr std::uint32_t NotificationOverride = 0xC0;
constexpr std::uint32_t Output = 0xD0;
constexpr std::uint32_t Requirements = 0xE0;
constexpr std::uint32_t DefaultRecipeState = 0xF0;
constexpr std::uint32_t bNotifyOnUnlock = 0xF1;
constexpr std::uint32_t UpdatedUnlockingRequirements = 0xF8;
constexpr std::uint32_t CraftingTime = 0x108;
constexpr std::uint32_t Category = 0x110;
constexpr std::uint32_t OrderingIndex = 0x138;
constexpr std::uint32_t DuplicatesBuilderActionData = 0x13C;
}  // namespace UUWECraftingRecipe

// FCraftingRecipeOutput size=88
namespace FCraftingRecipeOutput {
constexpr std::uint32_t Size = 88;
constexpr std::uint32_t ItemType = 0x0;
constexpr std::uint32_t NumItems = 0x28;
constexpr std::uint32_t CollisionCheckSize = 0x30;
constexpr std::uint32_t ClassesToIgnoreForCollisionCheck = 0x48;
}  // namespace FCraftingRecipeOutput

// FCraftingRecipeRequirement size=48
namespace FCraftingRecipeRequirement {
constexpr std::uint32_t Size = 48;
constexpr std::uint32_t ItemType = 0x0;
constexpr std::uint32_t NumItems = 0x28;
}  // namespace FCraftingRecipeRequirement

}  // namespace sn2kube::layout
