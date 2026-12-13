#pragma once

#include "Engine/World.h"

namespace Marau6Arena
{
inline constexpr TCHAR MapPath[] = TEXT("/Game/Marau6/Arena/Lvl_Terminal");
inline constexpr TCHAR MapName[] = TEXT("Lvl_Terminal");
inline constexpr int32 LayoutCount = 3;

struct FLootMove
{
    FVector From;
    FVector To;
};

struct FLayout
{
    const TCHAR* Name;
    FVector Cargo;
    TArray<FTransform, TInlineAllocator<3>> Patrols;
    TArray<FLootMove, TInlineAllocator<6>> LootMoves;

    FVector LootLocation(FVector Authored) const;
};

const FLayout& Layout(int32 Index);

inline bool IsTerminal(const UWorld* World)
{
    // In PIE the engine prepends the play instance to the map name.
    return World && World->GetMapName().EndsWith(MapName);
}
}
