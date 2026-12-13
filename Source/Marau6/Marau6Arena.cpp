#include "Marau6Arena.h"

FVector Marau6Arena::FLayout::LootLocation(FVector Authored) const
{
    for (const auto& Move : LootMoves)
        if (Move.From.Equals(Authored, 1.0)) return Move.To;
    return Authored;
}

const Marau6Arena::FLayout& Marau6Arena::Layout(int32 Index)
{
    const auto Patrol = [](double X, double Y, double Yaw)
    {
        return FTransform(FRotator(0, Yaw, 0), FVector(X, Y, 30));
    };
    static const FLayout Layouts[LayoutCount] =
    {
        {
            TEXT("PÓRTICO CENTRAL"), FVector(-35, -20, 43),
            {Patrol(120, -1440, -150), Patrol(570, 2310, 155), Patrol(3110, -280, -160)}, {}
        },
        {
            TEXT("CORREDOR SUL"), FVector(70, -1880, 43),
            {Patrol(420, -1410, 165), Patrol(-345, 2580, -125), Patrol(3480, -580, -120)},
            {
                {{-3670,-1340,24}, {-3630,-1880,24}},
                {{-1150,1560,25}, {-890,-1660,25}},
                {{540,-700,25}, {1010,-1750,25}},
                {{720,1690,25}, {570,-2510,25}},
                {{2660,-1980,25}, {2060,-1590,25}}
            }
        },
        {
            TEXT("CORREDOR NORTE"), FVector(250, 2110, 43),
            {Patrol(-430, -1110, 70), Patrol(920, 2250, 155), Patrol(2490, -280, 115)},
            {
                {{-3670,-1340,24}, {-3640,1090,24}},
                {{-1150,1560,25}, {-1100,2030,25}},
                {{540,-700,25}, {445,1620,25}},
                {{720,1690,25}, {945,2570,25}},
                {{2660,-1980,25}, {2800,1670,25}}
            }
        }
    };
    return Layouts[FMath::Clamp(Index, 0, LayoutCount - 1)];
}
