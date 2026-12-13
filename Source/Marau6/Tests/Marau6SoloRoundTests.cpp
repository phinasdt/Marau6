#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Marau6Persistence.h"
#include "Marau6PlayerController.h"
#include "Marau6Character.h"
#include "Marau6InventoryComponent.h"
#include "Marau6ItemLedger.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6SoloRoundTest,"Marau6.Persistence.SoloExtractionReconnect",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMarau6SoloRoundTest::RunTest(const FString&)
{
    auto* W=UWorld::CreateWorld(EWorldType::Game,false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(W);W->InitializeActorsForPlay(FURL());
    auto* ControllerClass=LoadClass<AMarau6PlayerController>(nullptr,TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonPlayerController.BP_FirstPersonPlayerController_C"));
    auto* PawnClass=LoadClass<AMarau6Character>(nullptr,TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter.BP_FirstPersonCharacter_C"));
    auto* PC=W->SpawnActor<AMarau6PlayerController>(ControllerClass);
    auto* Bridge=W->GetSubsystem<UMarau6Persistence>();
    Bridge->JournalPath=FPaths::ProjectSavedDir()/TEXT("Automation")/(FGuid::NewGuid().ToString()+TEXT(".json"));
    Bridge->RaidId=FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
    auto Reset=[&](){Bridge->Commands.Empty();Bridge->bReady=true;Bridge->bFatal=false;Bridge->bEntering=false;Bridge->bSending=false;PC->bInRaid=false;Bridge->Entered.Empty();Bridge->Completed.Empty();};
    Reset();Bridge->Entered.Add(1);Bridge->Completed.Add(1);Bridge->NextRound(PC);
    TestEqual(TEXT("A completed solo round queues exactly one close"),Bridge->Commands.Num(),1);
    if(!Bridge->Commands.IsEmpty())TestEqual(TEXT("Close precedes any next round"),Bridge->Commands[0].Path,FString(TEXT("/raids/close")));
    TestFalse(TEXT("No entries during round transition"),Bridge->CanMutate());
    Reset();Bridge->Entered.Add(1);Bridge->Entered.Add(2);Bridge->Completed.Add(1);Bridge->NextRound(PC);
    TestTrue(TEXT("A second active participant blocks reset"),Bridge->Commands.IsEmpty());
    Reset();Bridge->Entered.Add(1);Bridge->Entered.Add(2);Bridge->Completed.Add(1);Bridge->Completed.Add(2);Bridge->NextRound(PC);
    TestEqual(TEXT("Both completed participants can reset"),Bridge->Commands.Num(),1);
    Reset();Bridge->Entered.Add(1);Bridge->Completed.Add(2);Bridge->NextRound(PC);
    TestTrue(TEXT("Equal counts cannot substitute another participant result"),Bridge->Commands.IsEmpty());
    Reset();Bridge->NextRound(PC);TestTrue(TEXT("No participant cannot reset the map"),Bridge->Commands.IsEmpty());
    Reset();Bridge->Entered.Add(1);Bridge->Completed.Add(1);Bridge->bSending=true;Bridge->NextRound(PC);
    TestTrue(TEXT("Pending acknowledgement blocks transition"),Bridge->Commands.IsEmpty());

    Reset();const FGuid Owner(0x11111111,0x11111111,0x11111111,0x11111111);
    auto* Pawn=W->SpawnActor<AMarau6Character>(PawnClass);PC->Possess(Pawn);
    FMarau6Item Loot;Loot.Id=FGuid::NewGuid();Loot.Kind=EMarau6ItemKind::Scrap;Loot.Slot=4;
    auto* Ledger=W->GetSubsystem<UMarau6ItemLedger>();
    TestTrue(TEXT("Import collected item"),Ledger->Import(Pawn->GetInventory(),Owner,{Loot}));
    TestTrue(TEXT("Finalize extracted equipment"),Ledger->Finalize(Pawn->GetInventory(),true));
    PC->bUseBase=true;PC->BaseProfile=1;PC->bInRaid=true;PC->bBasicKit=true;
    Bridge->Entered.Add(1);Bridge->Claims.Add(1,PC);Bridge->AckSnapshot({1});
    TestFalse(TEXT("Extraction acknowledgement leaves basic preview for real saved gear"),PC->IsBasicKit());
    const FString Saved=FString::Printf(TEXT("{\"id\":\"11111111-1111-1111-1111-111111111111\",\"revision\":7,\"items\":[{\"id\":\"%s\",\"kind\":2,\"slot\":4,\"magazine\":0,\"reserve\":0}]}"),*Loot.Id.ToString(EGuidFormats::DigitsWithHyphensLower));
    if(!Bridge->Commands.IsEmpty() && Bridge->Commands.Last().Done)Bridge->Commands.Last().Done(Saved);
    TestTrue(TEXT("Extracted backpack item visible immediately"),PC->InventoryUIItemAt(4) && PC->InventoryUIItemAt(4)->Id==Loot.Id);
    Bridge->Commands.Empty();Bridge->Claims.Remove(1);
    auto* Reconnected=W->SpawnActor<AMarau6PlayerController>(ControllerClass);
    Reconnected->bUseBase=true;Reconnected->bBasicKit=true;Bridge->SelectProfile(Reconnected,1);
    if(!Bridge->Commands.IsEmpty() && Bridge->Commands.Last().Done)Bridge->Commands.Last().Done(Saved);
    TestFalse(TEXT("Reconnection shows completed profile equipment rather than kit preview"),Reconnected->IsBasicKit());
    TestTrue(TEXT("Saved item remains visible after reconnection"),Reconnected->InventoryUIItemAt(4) && Reconnected->InventoryUIItemAt(4)->Id==Loot.Id);
    Bridge->Commands.Empty();Bridge->Entered.Empty();Bridge->Completed.Empty();Bridge->Claims.Remove(1);
    auto* Returning=W->SpawnActor<AMarau6PlayerController>(ControllerClass);
    Returning->bUseBase=true;Returning->bBasicKit=true;Bridge->SelectProfile(Returning,1);
    if(!Bridge->Commands.IsEmpty() && Bridge->Commands.Last().Done)Bridge->Commands.Last().Done(Saved);
    TestFalse(TEXT("Saved gear is shown even after server round bookkeeping was reset"),Returning->IsBasicKit());
    TestTrue(TEXT("Server restart does not hide extracted backpack item"),Returning->InventoryUIItemAt(4) && Returning->InventoryUIItemAt(4)->Id==Loot.Id);
    Bridge->Commands.Empty();Bridge->Entered.Add(1);Bridge->Completed.Add(1);
    Bridge->SelectKit(Returning,true);TestTrue(TEXT("Completed participant can choose next kit"),Returning->IsBasicKit());
    Bridge->SelectProfile(Returning,2);TestEqual(TEXT("Completed participant can change profile"),Returning->GetBaseProfile(),2);
    Bridge->Commands.Empty();Bridge->NextRound(Reconnected);
    TestEqual(TEXT("Reconnected solo participant can request next round"),Bridge->Commands.Num(),1);
    Reset();Bridge->Entered.Add(1);Bridge->Completed.Add(1);Bridge->bEntering=true;Bridge->NextRound(PC);
    TestTrue(TEXT("An entry request in flight blocks round transition"),Bridge->Commands.IsEmpty());
    Reset();Bridge->Entered.Add(1);PC->BaseProfile=1;PC->bBasicKit=false;
    Bridge->SelectKit(PC,true);TestFalse(TEXT("Unfinished reservation cannot change kit"),PC->IsBasicKit());
    Bridge->SelectProfile(PC,2);TestEqual(TEXT("Unfinished reservation cannot change profile"),PC->GetBaseProfile(),1);
    Reset();Bridge->Claims.Empty();
    auto* Pristine=W->SpawnActor<AMarau6PlayerController>(ControllerClass);
    Pristine->bUseBase=true;Pristine->bBasicKit=true;Bridge->SelectProfile(Pristine,1);
    if(!Bridge->Commands.IsEmpty() && Bridge->Commands.Last().Done)Bridge->Commands.Last().Done(TEXT("{\"revision\":0,\"items\":[]}"));
    TestTrue(TEXT("Pristine profile retains the basic preview"),Pristine->IsBasicKit());
    TestEqual(TEXT("Pristine basic preview still has four items"),Pristine->GetInventoryUIItems().Num(),4);
    IFileManager::Get().Delete(*Bridge->JournalPath);
    GEngine->DestroyWorldContext(W);W->DestroyWorld(false);if(W->IsRooted())W->RemoveFromRoot();return true;
}
#endif
