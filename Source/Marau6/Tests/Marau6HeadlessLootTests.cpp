#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Marau6LootActor.h"
#include "Marau6ItemLedger.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6HeadlessLootTest,"Marau6.Inventory.ServerStrippedVisuals",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMarau6HeadlessLootTest::RunTest(const FString&)
{
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    World->InitializeActorsForPlay(FURL());
    UMarau6ItemLedger* Ledger=World->GetSubsystem<UMarau6ItemLedger>();
    for(EMarau6ItemKind Kind:{EMarau6ItemKind::Rifle,EMarau6ItemKind::Supply,EMarau6ItemKind::Scrap,EMarau6ItemKind::Ammo})
    {
        auto* Loot=World->SpawnActor<AMarau6LootActor>();
        // Server cooking strips render-only components from authored actors.
        Loot->Label->DestroyComponent();Loot->Label=nullptr;
        Loot->Mesh->DestroyComponent();Loot->Mesh=nullptr;
        Ledger->RegisterSeed(Loot,Kind);
        TestTrue(TEXT("Item identity survives stripped presentation"),Loot->GetItem().Id.IsValid());
        TestTrue(TEXT("Pickup bounds remain usable"),Loot->Bounds->GetUnscaledBoxExtent().GetMin()>0);
        TestEqual(TEXT("Pickup trace remains authoritative"),Loot->Bounds->GetCollisionResponseToChannel(ECC_Visibility),ECR_Block);
        Loot->OnRep_Item();
    }
    TestEqual(TEXT("One record per physical loot actor"),Ledger->GetItemCount(),4);
    GEngine->DestroyWorldContext(World);World->DestroyWorld(false);
    if(World->IsRooted())World->RemoveFromRoot();
    return true;
}
#endif
