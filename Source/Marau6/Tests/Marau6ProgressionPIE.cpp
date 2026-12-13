#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Marau6Arena.h"
#include "Marau6PIEFixtures.h"
#include "Marau6Bot.h"
#include "Marau6CargoCache.h"
#include "Marau6Character.h"
#include "Marau6HUDWidget.h"
#include "Marau6InventoryWidget.h"
#include "Marau6DestructibleSection.h"
#include "Marau6ExtractionZone.h"
#include "Marau6InventoryComponent.h"
#include "Marau6LootActor.h"
#include "Marau6Persistence.h"
#include "Marau6PlayerController.h"

#include "AIController.h"
#include "Engine/DamageEvents.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "NavigationSystem.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UnrealClient.h"

namespace
{
using namespace Marau6PIE;

class FProgressionFlow : public IAutomationLatentCommand
{
public:
    FProgressionFlow(FAutomationTestBase& InTest, ULevelEditorPlaySettings* InSettings, bool bInSolo)
        : Test(InTest), Settings(InSettings), bSolo(bInSolo) {}
    bool Update() override;

private:
    enum class EStage
    {
        Ready, Select, Enter, SetUpBot, FireAtWall, MeasureHearing, Vision, LoseVision,
        Cover, Cargo, Contest, LoseCargo, Reopen, Award, PickPart, MoveToExit,
        ConfirmFirstResult, Craft, MoveMedkit, NextRound, ConfirmKit, ExtractAgain, Complete
    };

    void Next(EStage NextStage, double Delay = 0.)
    {
        Stage = NextStage;
        Started = FPlatformTime::Seconds();
        NextAt = Started + Delay;
    }

    bool Error(const FString& Text)
    {
        Test.AddError(Text);
        return true;
    }

    void Passed(const TCHAR* Text)
    {
        UE_LOG(LogTemp, Display, TEXT("MARAU6_PROGRESSION %s"), Text);
    }

    bool CheckBots(UWorld& World, const FTestPlayer& Player);
    bool CheckProgression(UWorld& World, UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players);

    FAutomationTestBase& Test;
    TStrongObjectPtr<ULevelEditorPlaySettings> Settings;
    bool bSolo;
    EStage Stage = EStage::Ready;
    double Started = FPlatformTime::Seconds();
    double AllStart = Started;
    double NextAt = 0.;
    double NextServerShot = 0.;
    int32 EnteredCount = 0;
    int32 ShotsSent = 0;
    bool bRequested = false;
    bool bContestRequested = false;
    TWeakObjectPtr<AMarau6Bot> TestBot;
    FVector Impact;
    FVector SightMemory;
    FVector CoverStart;
    FString FirstRound;
    FGuid Reward;
    FGuid Part;
    FGuid Medkit;
    TSet<FGuid> BeforeCraft;
    TArray<FGuid> PartsSpent;
    TArray<FGuid> ExtraParts;
    int32 CraftRevision = 0;
};

bool FProgressionFlow::CheckBots(UWorld& World, const FTestPlayer& Player)
{
    switch (Stage)
    {
    case EStage::SetUpBot:
    {
        AMarau6DestructibleSection* Wall = nullptr;
        for (TActorIterator<AMarau6DestructibleSection> It(&World); It; ++It)
            if (It->GetBarrierIndex() == 0) Wall = *It;
        if (!Wall) return Error(TEXT("Missing Hangar-Triagem wall"));

        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Impact = Wall->GetActorLocation() + FVector(0, 0, 30);
        TestBot = World.SpawnActor<AMarau6Bot>(Wall->GetActorLocation() + FVector(-190, 0, -23), FRotator::ZeroRotator, Spawn);
        if (!TestBot.IsValid()) return Error(TEXT("Could not create perception fixture bot"));
        TestBot->SetActorTickEnabled(false);
        TestBot->GetCharacterMovement()->DisableMovement();
        Player.Position(Wall->GetActorLocation() + FVector(290, 0, -24), Impact);
        Next(EStage::FireAtWall, .65);
        return false;
    }
    case EStage::FireAtWall:
        if (Player.Server()->GetMagazineAmmo() != 20 - ShotsSent || World.GetTimeSeconds() < NextServerShot) return false;
        if (ShotsSent == 4)
        {
            Next(EStage::Vision);
            return false;
        }
        Test.TestFalse(TEXT("Intact or damaged panel still blocks bot visibility before the fourth shot"),
            TestBot->CanSee(Player.Server()));
        Player.AimAt(Impact);
        Player.Fire();
        ++ShotsSent;
        NextServerShot = World.GetTimeSeconds() + .24;
        Next(ShotsSent == 1 ? EStage::MeasureHearing : EStage::FireAtWall, .35);
        return false;
    case EStage::MeasureHearing:
        if (Player.Server()->GetMagazineAmmo() != 19) return false;
        Test.TestTrue(TEXT("Bot heard the real client shot through a nearby intact wall"),
            TestBot->GetLastHeard().Equals(Player.Server()->GetPawnViewLocation(), 36.));
        TestBot->StepAI();
        Test.TestEqual(TEXT("Sound produces investigation without visual target"), TestBot->GetBotState(), EMarau6BotState::Investigate);
        Test.TestEqual(TEXT("Hearing alone never fires"), TestBot->GetShotCount(), 0);
        Passed(TEXT("accepted client shot led to investigation behind intact wall"));
        Next(EStage::FireAtWall);
        return false;
    case EStage::Vision:
        Test.TestTrue(TEXT("Sightline opens through the newly broken panel"), TestBot->CanSee(Player.Server()));
        TestBot->StepAI();
        Test.TestEqual(TEXT("Seeing the shooter leads to combat"), TestBot->GetBotState(), EMarau6BotState::Combat);
        SightMemory = TestBot->GetLastSeen();
        Player.Position(Player.Server()->GetActorLocation() + FVector(0, 530, 0), Impact);
        Next(EStage::LoseVision, .4);
        return false;
    case EStage::LoseVision:
    {
        auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
        if (!Nav || Nav->HasDirtyAreasQueued() || Nav->IsNavigationBuildInProgress()) return false;
        Test.TestFalse(TEXT("After leaving the hole the player is hidden"), TestBot->CanSee(Player.Server()));
        CoverStart = TestBot->GetActorLocation();
        TestBot->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
        if (auto* AI = Cast<AAIController>(TestBot->GetController())) AI->StopMovement();
        TestBot->StepAI();
        if (!Test.TestEqual(TEXT("Loss of line of sight chooses actual reachable cover"),
            TestBot->GetBotState(), EMarau6BotState::SeekCover)) return true;
        Test.TestEqual(TEXT("Cover uses last seen position rather than current hidden position"), TestBot->GetLastSeen(), SightMemory);
        Next(EStage::Cover, .4);
        return false;
    }
    case EStage::Cover:
    {
        const FGuid BotId = TestBot->GetLootId();
        AMarau6Bot* ClientBot = nullptr;
        for (TActorIterator<AMarau6Bot> It(Player.Local->GetWorld()); It; ++It)
            if (It->GetLootId() == BotId) ClientBot = *It;
        if (!ClientBot || ClientBot->GetBotState() != EMarau6BotState::SeekCover
            || FVector::Dist2D(TestBot->GetActorLocation(), CoverStart) < 105.) return false;
        Test.TestEqual(TEXT("Bot does not shoot after losing the target"), TestBot->GetShotCount(), 0);
        FCollisionQueryParams Query(SCENE_QUERY_STAT(Marau6CoverProof), false, TestBot.Get());
        Query.AddIgnoredActor(Player.Server());
        Test.TestTrue(TEXT("The chosen cover actually blocks the last known firing line"),
            World.LineTraceTestByChannel(SightMemory + FVector(0, 0, 60),
                TestBot->GetCoverPoint() + FVector(0, 0, 145), ECC_Pawn, Query));
        Passed(TEXT("cover reached via navigation and replicated to the client"));
        TestBot->Destroy();
        Next(EStage::Cargo);
        return false;
    }
    default:
        return Error(TEXT("Unexpected bot test phase"));
    }
}

bool FProgressionFlow::CheckProgression(UWorld& World, UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players)
{
    const FTestPlayer& First = Players[0];
    const FTestPlayer& Winner = bSolo ? First : Players[1];
    auto* Cargo = FirstActor<AMarau6CargoCache>(World);
    if (!Cargo) return Error(TEXT("The Terminal did not prepare a cargo container"));
    auto* ClientCargo = FirstActor<AMarau6CargoCache>(*Winner.Local->GetWorld());
    if (!ClientCargo) return false;

    const FVector Center = Cargo->GetActorLocation();
    const FVector Spot = Center + FVector(0, 0, 19);
    const auto EnterExtraction = [&](const FTestPlayer& Player)
    {
        for (TActorIterator<AMarau6ExtractionZone> It(&World); It; ++It)
        {
            if (!It->IsOpen()) continue;
            const FVector Position = It->GetActorLocation() + FVector(0, 0, 96);
            Player.Position(Position, Position + FVector(100, 0, 0));
            return true;
        }
        return false;
    };

    switch (Stage)
    {
    case EStage::Cargo:
        First.Position(FVector(Center.X - 157, Center.Y, 96), Spot);
        if (!bSolo) Winner.Position(FVector(Center.X + 164, Center.Y, 96), Spot);
        Next(EStage::Contest, .6);
        return false;
    case EStage::Contest:
        First.AimAt(Spot);
        if (!bRequested)
        {
            First.Client()->ServerOpenCargo();
            bRequested = true;
            return false;
        }
        if (Cargo->GetOpener() != First.Server()) return false;
        if (!bSolo)
        {
            if (ClientCargo->GetOpener() == nullptr) return false;
            Test.TestEqual(TEXT("Other client sees that cargo is busy"), ClientCargo->Prompt(*Winner.Client()),
                FString(TEXT("OUTRO JOGADOR ABRINDO")));
            Winner.AimAt(Spot);
            Winner.Client()->ServerOpenCargo();
            bContestRequested = true;
        }
        Capture(*First.Local, bSolo ? TEXT("progression-solo-cargo.png") : TEXT("progression-duo-cargo.png"));
        bRequested = false;
        Next(EStage::LoseCargo, .55);
        return false;
    case EStage::LoseCargo:
        Test.TestEqual(TEXT("A competing request does not replace the opener"), Cargo->GetOpener(),
            static_cast<const AMarau6Character*>(First.Server()));
        Test.TestFalse(TEXT("Cargo completion cannot happen early"), Cargo->IsOpened());
        First.Position(FVector(Center.X - 670, Center.Y, 96), Spot);
        Next(EStage::Reopen, .4);
        return false;
    case EStage::Reopen:
        if (Cargo->GetOpener()) return false;
        Test.TestFalse(TEXT("Leaving cancels opening without granting loot"), Cargo->IsOpened());
        if (bSolo) Winner.Position(FVector(Center.X - 157, Center.Y, 96), Spot);
        Passed(TEXT("range cancellation released the objective"));
        Next(EStage::Award, .6);
        return false;
    case EStage::Award:
        if (!bRequested)
        {
            Winner.AimAt(Spot);
            Winner.Client()->ServerOpenCargo();
            bRequested = true;
            return false;
        }
        if (!Cargo->IsOpened() || !ClientCargo->IsOpened()) return false;
        if (!ItemWithId(Winner.Client()->GetInventory()->GetSnapshot().Items, Reward)) return false;
        if (bContestRequested)
        {
            Test.TestNull(TEXT("The competing player has no copy"), ItemWithId(First.Client()->GetInventory()->GetSnapshot().Items, Reward));
        }
        Winner.Client()->ServerOpenCargo();
        Test.TestEqual(TEXT("Module is awarded into the backpack"), ItemWithId(Winner.Client()->GetInventory()->GetSnapshot().Items, Reward)->Kind,
            EMarau6ItemKind::NavigationModule);
        Passed(TEXT("completed cargo grants its one round-identified module"));
        bRequested = false;
        for (TActorIterator<AMarau6LootActor> It(&World); It; ++It)
        {
            const FVector Location = It->GetActorLocation();
            if (It->GetItem().Kind == EMarau6ItemKind::Scrap && Location.Equals(FVector(-1150, 1560, 25), 4.))
            {
                Part = It->GetItem().Id;
                Winner.Position(FVector(Location.X - 145, Location.Y - 30, 96), Location);
                break;
            }
        }
        if (!Part.IsValid()) return Error(TEXT("Missing authored Triagem scrap"));
        Next(EStage::PickPart, .65);
        return false;
    case EStage::PickPart:
    {
        auto* Loot = LootWithId(*Winner.Local->GetWorld(), Part);
        if (!Loot) return false;
        Winner.AimAt(Loot->GetActorLocation());
        Winner.Client()->GetInventory()->ServerPickup(Loot, Part);
        Next(EStage::MoveToExit);
        return false;
    }
    case EStage::MoveToExit:
        if (!ItemWithId(Winner.Client()->GetInventory()->GetSnapshot().Items, Part)) return false;
        if (!bSolo) First.Server()->TakeDamage(100.f, FDamageEvent(), nullptr, nullptr);
        if (!EnterExtraction(Winner)) return Error(TEXT("Missing extraction"));
        Next(EStage::ConfirmFirstResult);
        return false;
    case EStage::ConfirmFirstResult:
    {
        if (!Bridge.IsSettled() || Winner.Local->IsInRaid()) return false;
        const auto& Items = Winner.Local->GetInventoryUIItems();
        const auto* PrizeItem = ItemWithId(Items, Reward);
        const auto* ScrapItem = ItemWithId(Items, Part);
        if (!PrizeItem || !ScrapItem) return false;
        Test.TestTrue(TEXT("Prize reaches the stash exactly once"),
            PrizeItem->Slot >= 100 && Items.FilterByPredicate([&](const FMarau6Item& Item) { return Item.Id == Reward; }).Num() == 1);
        Test.TestTrue(TEXT("The result shown at the base includes the confirmed prize"),
            Winner.Local->GetLastRaidSummary().Contains(TEXT("1× Módulo de navegação")));
        if (!bSolo)
        {
            if (First.Local->IsInRaid() || First.Local->GetLastRaidSummary().IsEmpty()) return false;
            Test.TestTrue(TEXT("Elimination report includes the lost rifle in the other client"),
                First.Local->GetLastRaidSummary().Contains(TEXT("Perdidos   1× Rifle")));
        }
        if (Winner.Local->IsBasicKit()) return false;
        if (ScrapItem->Slot < 100)
        {
            int32 FreeStash = 100;
            while (FreeStash < 132 && Winner.Local->InventoryUIItemAt(FreeStash)) ++FreeStash;
            if (FreeStash == 132) return Error(TEXT("Test stash unexpectedly full"));
            Winner.Local->ServerBaseMove(ScrapItem->Slot, FreeStash);
        }
        Next(EStage::Craft, .45);
        return false;
    }
    case EStage::Craft:
        if (!Winner.Local->CanUseWorkshop(EMarau6WorkshopAction::Medkit)) return false;
        {
            auto Before = Winner.Local->GetInventoryUIItems();
            Before.Sort([](const FMarau6Item& A, const FMarau6Item& B) { return A.Slot < B.Slot; });
            for (const auto& Item : Before)
            {
                BeforeCraft.Add(Item.Id);
                if (Item.Kind == EMarau6ItemKind::Scrap && Item.Slot >= 100)
                {
                    (PartsSpent.Num() < Marau6Craft::MedkitParts ? PartsSpent : ExtraParts).Add(Item.Id);
                }
            }
        }
        CraftRevision = Winner.Local->InventoryUIRevision();
        Capture(*Winner.Local, bSolo ? TEXT("progression-solo-workshop.png") : TEXT("progression-duo-workshop.png"));
        Winner.Local->UseWorkshop(EMarau6WorkshopAction::Medkit);
        Winner.Local->ServerUseWorkshop(EMarau6WorkshopAction::Medkit, CraftRevision);
        Next(EStage::MoveMedkit);
        return false;
    case EStage::MoveMedkit:
    {
        const auto& NewItems = Winner.Local->GetInventoryUIItems();
        const auto* Built = NewItems.FindByPredicate([&](const FMarau6Item& Item)
        {
            return !BeforeCraft.Contains(Item.Id) && Item.Kind == EMarau6ItemKind::Supply;
        });
        if (!Built || !Bridge.IsSettled()) return false;
        Test.TestEqual(TEXT("A repeated craft request produces one new identity"),
            NewItems.FilterByPredicate([&](const FMarau6Item& Item) { return !BeforeCraft.Contains(Item.Id); }).Num(), 1);
        Test.TestEqual(TEXT("Craft only commits one profile revision"), Winner.Local->InventoryUIRevision(), CraftRevision + 1);
        for (const FGuid Id : PartsSpent) Test.TestNull(TEXT("The recipe spent this piece"), ItemWithId(NewItems, Id));
        for (const FGuid Id : ExtraParts) Test.TestNotNull(TEXT("The recipe preserved extra parts"), ItemWithId(NewItems, Id));
        Test.TestTrue(TEXT("A crafted medkit is stored in the stash"), Built->Slot >= 100);
        Medkit = Built->Id;
        Winner.Local->ServerBaseMove(Built->Slot, Marau6Slots::SafeStart);
        Next(EStage::NextRound);
        return false;
    }
    case EStage::NextRound:
        if (Winner.Local->InventoryRequestPending() || !Winner.Local->InventoryUIItemAt(Marau6Slots::SafeStart)
            || Winner.Local->InventoryUIItemAt(Marau6Slots::SafeStart)->Id != Medkit) return false;
        Winner.Local->ServerNextRound();
        bRequested = false;
        Next(EStage::ConfirmKit);
        return false;
    case EStage::ConfirmKit:
        if (Bridge.GetRoundId() == FirstRound || !Bridge.CanMutate()) return false;
        Test.TestFalse(TEXT("New round restores the sealed crate"), Cargo->IsOpened());
        if (!bRequested)
        {
            Winner.Local->ServerEnterRaid();
            bRequested = true;
            return false;
        }
        if (!Winner.Local->IsInRaid() || !ItemWithId(Winner.Client()->GetInventory()->GetSnapshot().Items, Medkit)) return false;
        Passed(TEXT("crafted medkit arrives in the next kit with the same identity"));
        if (!EnterExtraction(Winner)) return Error(TEXT("Missing next-round extraction"));
        Next(EStage::ExtractAgain);
        return false;
    case EStage::ExtractAgain:
        if (!Bridge.IsSettled() || Winner.Local->IsInRaid()) return false;
        if (!ItemWithId(Winner.Local->GetInventoryUIItems(), Medkit)) return false;
        Test.TestNotNull(TEXT("The stored prize persists through the next extraction"),
            ItemWithId(Winner.Local->GetInventoryUIItems(), Reward));
        Next(EStage::Complete);
        return false;
    case EStage::Complete:
        Passed(TEXT("all gameplay checks passed"));
        return true;
    default:
        return Error(TEXT("Unexpected progression test phase"));
    }
}

bool FProgressionFlow::Update()
{
    const double Now = FPlatformTime::Seconds();
    if (Now - AllStart > 150. || Now - Started > 23.)
    {
        return Error(FString::Printf(TEXT("Progression scenario timed out in stage %d (shots %d)"), int32(Stage), ShotsSent));
    }
    if (Now < NextAt) return false;

    UWorld* Server = nullptr;
    TArray<AMarau6PlayerController*> Clients;
    for (const FWorldContext& Context : GEngine->GetWorldContexts())
    {
        UWorld* World = Context.World();
        if (!World || World->WorldType != EWorldType::PIE || !Marau6Arena::IsTerminal(World)) continue;
        if (World->GetNetMode() == NM_DedicatedServer) Server = World;
        else if (auto* PC = World->GetFirstPlayerController<AMarau6PlayerController>(); PC && PC->GetPawn()) Clients.Add(PC);
    }
    if (!Server || Clients.Num() != (bSolo ? 1 : 2)) return false;
    auto& Bridge = *Server->GetSubsystem<UMarau6Persistence>();

    if (Stage == EStage::Ready)
    {
        if (!Bridge.CanMutate() || !FirstActor<AMarau6CargoCache>(*Server)) return false;
        FirstRound = Bridge.GetRoundId();
        if (!FGuid::Parse(FirstRound, Reward)) return Error(TEXT("Invalid round identity"));
        for (int32 Index = 0; Index < Clients.Num(); ++Index) Clients[Index]->ServerSelectProfile(Index + 1);
        Next(EStage::Select);
        return false;
    }

    FTestPlayer Players[2];
    for (int32 Index = 0; Index < Clients.Num(); ++Index) Players[Index].Local = Clients[Index];
    for (TActorIterator<AMarau6PlayerController> It(Server); It; ++It)
    {
        const int32 Profile = It->GetBaseProfile();
        if (Profile >= 1 && Profile <= Clients.Num()) Players[Profile - 1].Remote = *It;
    }
    for (int32 Index = 0; Index < Clients.Num(); ++Index)
    {
        if (!Players[Index].Server() || !Players[Index].Client() || Clients[Index]->GetBaseJson().IsEmpty()) return false;
    }
    if (Stage == EStage::Select)
    {
        Next(EStage::Enter);
        return false;
    }
    if (Stage == EStage::Enter)
    {
        const auto& Player = Players[EnteredCount];
        if (Player.Local->IsInRaid())
        {
            bRequested = false;
            if (++EnteredCount == Clients.Num()) Next(EStage::SetUpBot);
        }
        else if (!bRequested && Bridge.CanMutate())
        {
            Player.Local->ServerEnterRaid();
            bRequested = true;
        }
        return false;
    }
    if (Stage <= EStage::Cover) return CheckBots(*Server, Players[0]);
    return CheckProgression(*Server, Bridge, MakeArrayView(Players, Clients.Num()));
}

bool StartProgressionPIE(FAutomationTestBase& Test, bool bSolo)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("Marau6Integration")))
    {
        Test.AddError(TEXT("Use the local progression integration launcher"));
        return false;
    }
    FAutomationEditorCommonUtils::LoadMap(Marau6Arena::MapPath);
    auto* Settings = DuplicateObject(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
    Settings->SetPlayNetMode(PIE_Client);
    Settings->SetPlayNumberOfClients(bSolo ? 1 : 2);
    Settings->SetRunUnderOneProcess(true);
    Settings->NewWindowWidth = 1200;
    Settings->NewWindowHeight = 830;
    FRequestPlaySessionParams Params;
    Params.EditorPlaySettings = Settings;
    Params.bAllowOnlineSubsystem = false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIEForAutomationCommand(Params));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4));
    ADD_LATENT_AUTOMATION_COMMAND(FProgressionFlow(Test, Settings, bSolo));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2));
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProgressionSoloTest, "EditorLifecycle.ProgressionSolo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FProgressionSoloTest::RunTest(const FString&) { return StartProgressionPIE(*this, true); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProgressionDuoTest, "EditorLifecycle.ProgressionDuo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FProgressionDuoTest::RunTest(const FString&) { return StartProgressionPIE(*this, false); }
#endif
