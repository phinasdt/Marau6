#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Marau6Arena.h"
#include "Editor.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Tests/AutomationEditorCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6BotMapTest, "Marau6.Bots.MapNavigation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarau6BotMapTest::RunTest(const FString&)
{
    FAutomationEditorCommonUtils::LoadMap(Marau6Arena::MapPath);
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!TestTrue(TEXT("Opened the playable Terminal map"), Marau6Arena::IsTerminal(World))) return false;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    if (!TestNotNull(TEXT("Arena navigation system"), Nav)) return false;

    int32 Markers = 0;
    for (TActorIterator<ATargetPoint> It(World); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("Marau6BotSpawn"))) continue;
        ++Markers;
        FNavLocation Projected;
        TestTrue(TEXT("Bot spawn is on navigation"),
            Nav->ProjectPointToNavigation(It->GetActorLocation(), Projected, FVector(100, 100, 100)));
    }
    TestEqual(TEXT("Exactly three authored bot markers"), Markers, 3);

    FNavLocation Hangar;
    FNavLocation Triagem;
    const FVector Search(95, 95, 125);
    if (!TestTrue(TEXT("Both sides of the bulkhead are navigable"),
        Nav->ProjectPointToNavigation(FVector(-2150, 1100, 0), Hangar, Search)
        && Nav->ProjectPointToNavigation(FVector(-1050, 1100, 0), Triagem, Search)))
    {
        return false;
    }

    FHitResult Hit;
    const FVector Clearance(0, 0, 96);
    TestTrue(TEXT("The direct route crosses the solid bulkhead"),
        World->SweepSingleByChannel(Hit, Hangar.Location + Clearance, Triagem.Location + Clearance,
            FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(32, 90)));
    auto* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, Hangar.Location, Triagem.Location);
    return TestTrue(TEXT("A valid bot route detours through a side passage"),
        Path && Path->IsValid() && !Path->IsPartial() && Path->PathPoints.Num() > 2
        && Path->GetPathLength() > FVector::Dist2D(Hangar.Location, Triagem.Location) * 1.1);
}
#endif
