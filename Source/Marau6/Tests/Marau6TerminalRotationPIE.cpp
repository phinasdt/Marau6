#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Marau6Arena.h"
#include "Marau6Bot.h"
#include "Marau6Bots.h"
#include "Marau6CargoCache.h"
#include "Marau6ExtractionZone.h"
#include "Marau6InventoryComponent.h"
#include "Marau6ItemLedger.h"
#include "Marau6Persistence.h"
#include "Marau6PIEFixtures.h"

#include "Dom/JsonObject.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Misc/AutomationTest.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"

namespace
{
using namespace Marau6PIE;
using EAction = EMarau6WorkshopAction;
constexpr TCHAR RenderFlag[] = TEXT("Marau6TerminalRotationRender");

AMarau6ExtractionZone* FindExit(UWorld& World, bool bPanel)
{
    for (TActorIterator<AMarau6ExtractionZone> It(&World); It; ++It)
        if (It->IsTerminalExit() && It->RequiresPanel() == bPanel) return *It;
    return nullptr;
}

FVector StandingAt(const AMarau6ExtractionZone& Exit, FVector Offset = FVector::ZeroVector)
{
    return Exit.GetActorLocation() + Offset + FVector(0, 0, 96);
}

class FTerminalRotationFlow final : public IAutomationLatentCommand
{
public:
    FTerminalRotationFlow(FAutomationTestBase& InTest, ULevelEditorPlaySettings* InSettings, int32 InClients)
        : Test(InTest), Settings(InSettings), ClientCount(InClients) {}
    bool Update() override;

private:
    enum class EPhase : uint8
    {
        Select, ObserveRound, Enter, AimAtCargo, TakeCargo, UseAmmo,
        SetExits, CheckLock, AimAtPanel, StartTimers, CheckTimers, RetryTimers, Results,
        Unlock, Craft, StowAmmo, NextRound, DisconnectResult
    };

    void Go(EPhase NewPhase, double Delay = 0.)
    {
        Phase = NewPhase;
        Started = FPlatformTime::Seconds();
        ResumeAt = Started + Delay;
        bSent = false;
    }
    bool Fail(const FString& Reason)
    {
        Test.AddError(Reason);
        return true;
    }
    void Log(const TCHAR* Message) const
    {
        UE_LOG(LogTemp, Display, TEXT("MARAU6_ROTATION cycle=%d %s"), Round, Message);
    }
    void CaptureView(AMarau6PlayerController& PC, const TCHAR* Solo, const TCHAR* Duo) const
    {
        Capture(PC, ClientCount == 1 ? Solo : Duo, RenderFlag);
    }
    bool ObserveRound(UWorld& World, UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players);
    bool RunRaid(UWorld& World, UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players);
    bool RunWorkshop(UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players);
    bool VerifyDisconnect(UWorld& World, UMarau6Persistence& Bridge, const FTestPlayer& First);
    void PlaceAtExits(TConstArrayView<FTestPlayer> Players, AMarau6ExtractionZone& Patio,
        AMarau6ExtractionZone& Shelter, bool bOutside) const;

    FAutomationTestBase& Test;
    TStrongObjectPtr<ULevelEditorPlaySettings> Settings;
    const int32 ClientCount;
    EPhase Phase = EPhase::Select;
    double Started = FPlatformTime::Seconds(), ResumeAt = 0., Began = Started;
    bool bSent = false, bCancelled = false, bFastFirst = false;
    int32 Round = 0, EntryIndex = 0, Protected = INDEX_NONE, BeforeReserve = 0, Revision = 0;
    FString Raid;
    FGuid Prize, RoundPrize, AmmoBox, DisconnectedOwner, DisconnectedRifle;
    TSet<FGuid> PreviousLoot, BeforeCraft;
    TArray<FGuid> SpentParts;
};

bool FTerminalRotationFlow::ObserveRound(UWorld& World, UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players)
{
    if (!Bridge.CanMutate() || !Bridge.IsSettled() || Bridge.GetRoundId() == Raid) return false;
    auto* Cargo = FirstActor<AMarau6CargoCache>(World);
    auto* Shelter = FindExit(World, true);
    auto* Patio = FindExit(World, false);
    if (!Cargo || !Shelter || !Patio || World.GetSubsystem<UMarau6Bots>()->GetSpawnedCount() != 3) return false;
    const int32 LayoutIndex = Round % Marau6Arena::LayoutCount;
    const auto& Layout = Marau6Arena::Layout(LayoutIndex);
    TArray<AMarau6LootActor*> Loot;
    for (TActorIterator<AMarau6LootActor> It(&World); It; ++It) Loot.Add(*It);
    TArray<AMarau6Bot*> Bots;
    for (TActorIterator<AMarau6Bot> It(&World); It; ++It) Bots.Add(*It);

    for (const auto& Player : Players)
    {
        UWorld& Client = *Player.Local->GetWorld();
        const auto* ClientCargo = FirstActor<AMarau6CargoCache>(Client);
        const auto* ClientShelter = FindExit(Client, true);
        if (!ClientCargo || ClientCargo->GetLayout() != LayoutIndex
            || !ClientCargo->GetActorLocation().Equals(Layout.Cargo, 2.) || !ClientShelter || ClientShelter->IsOpen()) return false;

        TSet<FGuid> ClientBots;
        for (TActorIterator<AMarau6Bot> It(&Client); It; ++It) ClientBots.Add(It->GetLootId());
        for (const auto* Bot : Bots) if (!ClientBots.Contains(Bot->GetLootId())) return false;

        int32 CargoCount = 0;
        for (TActorIterator<AMarau6CargoCache> It(&Client); It; ++It) ++CargoCount;
        Test.TestEqual(TEXT("Each client sees exactly one sealed objective"), CargoCount, 1);
        Test.TestFalse(TEXT("The new layout starts with the cargo sealed"), ClientCargo->IsOpened());
        for (const auto* Seed : Loot)
        {
            const auto* Copy = LootWithId(Client, Seed->GetItem().Id);
            if (!Copy) return false;
            Test.TestTrue(TEXT("Client and server share loot transforms"),
                Copy->GetActorLocation().Equals(Seed->GetActorLocation(), 2.));
        }
    }

    Test.TestEqual(TEXT("Server advances the Terminal sequence once"), Bridge.GetTerminalLayout(), LayoutIndex);
    Test.TestTrue(TEXT("Cargo moved to the authored location"), Cargo->GetActorLocation().Equals(Layout.Cargo, 1.));
    Test.TestEqual(TEXT("All authored loot plus rifle ammo appears once"), Loot.Num(), 14);
    Test.TestEqual(TEXT("Three distinct patrols are active"), Bots.Num(), 3);
    Test.TestTrue(TEXT("The patio opens automatically and the shelter resets locked"), Patio->IsOpen() && !Shelter->IsOpen());
    for (const auto& Patrol : Layout.Patrols)
        Test.TestTrue(TEXT("A bot spawned at the projected layout patrol origin"), Bots.ContainsByPredicate([&](const AMarau6Bot* Bot)
        {
            return FVector::Dist2D(Bot->GetPatrolOrigin(), Patrol.GetLocation()) < 335.;
        }));
    for (auto* Bot : Bots) Bot->SetActorTickEnabled(false);

    TSet<FGuid> NewLoot;
    for (const auto* Seed : Loot)
    {
        const FGuid Id = Seed->GetItem().Id;
        Test.TestTrue(TEXT("Every round has fresh unique loot IDs"), Id.IsValid() && !PreviousLoot.Contains(Id) && !NewLoot.Contains(Id));
        NewLoot.Add(Id);
    }
    for (const auto& Move : Layout.LootMoves)
        Test.TestTrue(TEXT("Rotated loot reaches the authored point"), Loot.ContainsByPredicate([&](const AMarau6LootActor* Seed)
        {
            return Seed->GetActorLocation().Equals(Move.To, 1.);
        }));
    PreviousLoot.Append(NewLoot);
    Raid = Bridge.GetRoundId();
    bCancelled = false;
    bFastFirst = false;
    EntryIndex = 0;
    Protected = ClientCount == 1 ? (Round == 1 || Round == 3 ? 0 : INDEX_NONE)
        : (Round == 0 || Round == 3 ? 1 : INDEX_NONE);
    Log(TEXT("cargo, loot, patrols and reset replicated"));
    Go(EPhase::Enter);
    return false;
}

void FTerminalRotationFlow::PlaceAtExits(TConstArrayView<FTestPlayer> Players, AMarau6ExtractionZone& Patio,
    AMarau6ExtractionZone& Shelter, bool bOutside) const
{
    for (int32 Index = 0; Index < Players.Num(); ++Index)
    {
        const auto& Exit = Index == Protected ? Shelter : Patio;
        FVector Offset(0, Index != Protected && Players.Num() == 2 ? (Index == 0 ? -60. : 60.) : 0., 0.);
        if (bOutside) Offset += Index == Protected ? FVector(0, -380, 0) : FVector(-430, 0, 0);
        Players[Index].Position(StandingAt(Exit, Offset), StandingAt(Exit) + FVector(100, 0, 35));
    }
}

bool FTerminalRotationFlow::RunRaid(UWorld& World, UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players)
{
    const auto& First = Players[0];
    auto* Patio = FindExit(World, false);
    auto* Shelter = FindExit(World, true);
    auto* Cargo = FirstActor<AMarau6CargoCache>(World);
    if (!Patio || !Shelter || !Cargo) return Fail(TEXT("A Terminal actor disappeared"));
    switch (Phase)
    {
    case EPhase::Enter:
    {
        const auto& Player = Players[EntryIndex];
        if (!Player.Local->IsInRaid() || !Player.Client()->CanParticipate() || !Player.Server()->CanParticipate())
        {
            if (!bSent && Bridge.CanMutate())
            {
                Player.Local->ServerEnterRaid();
                bSent = true;
            }
            return false;
        }
        bSent = false;
        if (++EntryIndex < Players.Num()) return false;
        if (Round < Marau6Arena::LayoutCount)
        {
            if (!FGuid::Parse(Raid, RoundPrize)) return Fail(TEXT("Invalid raid ID for cargo"));
            if (Round == 0) Prize = RoundPrize;
            const FVector CargoPoint = Cargo->GetActorLocation();
            First.Position(CargoPoint + FVector(-157, 0, 53), CargoPoint + FVector(0, 0, 18));
            Go(EPhase::AimAtCargo, .45);
        }
        else Go(EPhase::SetExits);
        return false;
    }
    case EPhase::AimAtCargo:
        First.AimAt(Cargo->GetActorLocation() + FVector(0, 0, 18));
        if (AMarau6CargoCache::LookedAt(*First.Server()) != Cargo || !AMarau6CargoCache::LookedAt(*First.Client())) return false;
        First.Client()->ServerOpenCargo();
        Go(EPhase::TakeCargo);
        return false;
    case EPhase::TakeCargo:
        if (!Cargo->IsOpened() || !ItemWithId(First.Client()->GetInventory()->GetSnapshot().Items, RoundPrize)) return false;
        if (ClientCount == 2) Test.TestNull(TEXT("Other profile did not receive the prize"),
            ItemWithId(Players[1].Client()->GetInventory()->GetSnapshot().Items, RoundPrize));
        Log(TEXT("client opened the relocated cargo and received this round's prize"));
        Go(Round == 1 ? EPhase::UseAmmo : EPhase::SetExits);
        return false;
    case EPhase::UseAmmo:
        if (!First.Client()->HasEquippedRifle()) return false;
        if (!bSent)
        {
            if (!ItemWithId(First.Client()->GetInventory()->GetSnapshot().Items, AmmoBox)) return false;
            BeforeReserve = First.Client()->GetReserveAmmo();
            First.Client()->GetInventory()->ServerMove(AmmoBox, Marau6Slots::Weapon);
            bSent = true;
            return false;
        }
        if (First.Client()->GetReserveAmmo() != BeforeReserve + Marau6Ammo::BoxRounds
            || ItemWithId(First.Client()->GetInventory()->GetSnapshot().Items, AmmoBox) || !Bridge.IsSettled()) return false;
        Log(TEXT("crafted box reached next round and added twenty rounds"));
        Go(EPhase::SetExits);
        return false;
    case EPhase::SetExits:
        if (Protected == INDEX_NONE) { Go(EPhase::StartTimers); return false; }
        Players[Protected].Position(StandingAt(*Shelter), Shelter->GetPanelLocation());
        Players[Protected].Client()->ServerActivateExtraction(); // distant/without a valid trace
        Go(EPhase::CheckLock, .65);
        return false;
    case EPhase::CheckLock:
    {
        const auto& User = Players[Protected];
        Test.TestFalse(TEXT("Distant panel requests cannot open the shelter"), Shelter->IsOpen());
        Test.TestTrue(TEXT("Presence in the closed shelter does not extract"),
            User.Server()->GetRaidState() == EMarau6RaidState::Active && User.Client()->GetExtractionSite().IsNone());
        User.Position(StandingAt(*Shelter, FVector(0, -380, 0)), Shelter->GetPanelLocation());
        Go(EPhase::AimAtPanel, .5);
        return false;
    }
    case EPhase::AimAtPanel:
    {
        const auto& User = Players[Protected];
        if (!bSent)
        {
            User.AimAt(Shelter->GetPanelLocation());
            if (AMarau6ExtractionZone::LookedAtPanel(*User.Server()) != Shelter
                || !AMarau6ExtractionZone::LookedAtPanel(*User.Client())) return false;
            if (Round <= 1) CaptureView(*User.Local, TEXT("terminal-rotation-solo-panel.png"), TEXT("terminal-rotation-duo-panel.png"));
            User.Client()->ServerActivateExtraction();
            bSent = true;
        }
        if (!Shelter->IsOpen()) return false;
        for (const auto& Player : Players)
        {
            const auto* Exit = FindExit(*Player.Local->GetWorld(), true);
            if (!Exit || !Exit->IsOpen()) return false;
        }
        Log(TEXT("panel unlocked via owning client and was visible to all"));
        Go(EPhase::StartTimers);
        return false;
    }
    case EPhase::StartTimers:
        Test.TestEqual(TEXT("Patio is three seconds"), Patio->GetHoldSeconds(), 3.f);
        Test.TestEqual(TEXT("Shelter is eight seconds"), Shelter->GetHoldSeconds(), 8.f);
        PlaceAtExits(Players, *Patio, *Shelter, false);
        Go(EPhase::CheckTimers);
        return false;
    case EPhase::CheckTimers:
        for (int32 Index = 0; Index < Players.Num(); ++Index)
        {
            const auto& Exit = Index == Protected ? *Shelter : *Patio;
            if (Players[Index].Client()->GetExtractionSite() != Exit.GetSiteName()) return false;
            Test.TestTrue(TEXT("Each player receives a fresh independent countdown"),
                Players[Index].Server()->GetExtractionSecondsRemaining() > Exit.GetHoldSeconds() - 1.f);
        }
        if (Round == 3)
        {
            const auto& Leaving = Players[Protected];
            auto* Driver = Leaving.Local->GetWorld()->GetNetDriver();
            auto* Connection = Driver ? Driver->ServerConnection.Get() : nullptr;
            const auto* Rifle = Leaving.Server()->GetInventory()->ItemAt(Marau6Slots::Weapon);
            if (!Connection || !Rifle) return Fail(TEXT("Missing active network connection or equipped rifle for disconnect"));
            DisconnectedOwner = Leaving.Server()->GetInventory()->GetSessionInventoryId();
            DisconnectedRifle = Rifle->Id;
            Test.AddExpectedError(TEXT("UEngine::BroadcastNetworkFailure: FailureType = ConnectionLost"),
                EAutomationExpectedErrorFlags::Contains, 1);
            Connection->Close();
            Go(EPhase::DisconnectResult);
            return false;
        }
        if (!bCancelled && (Round == 0 || (Round == 1 && ClientCount == 1)))
        {
            PlaceAtExits(Players, *Patio, *Shelter, true);
            Go(EPhase::RetryTimers);
            return false;
        }
        Go(EPhase::Results);
        return false;
    case EPhase::RetryTimers:
        for (const auto& Player : Players)
            if (Player.Client()->GetRaidState() != EMarau6RaidState::Active || !Player.Client()->GetExtractionSite().IsNone()) return false;
        bCancelled = true;
        Log(TEXT("leaving the zones cancelled the countdowns"));
        Go(EPhase::StartTimers);
        return false;
    case EPhase::Results:
    {
        if (Round == 0 && ClientCount == 2 && !bFastFirst && !First.Local->IsInRaid())
        {
            Test.TestTrue(TEXT("The second client stays in its longer extraction when the patio completes"),
                Players[1].Local->IsInRaid() && Players[1].Client()->GetRaidState() == EMarau6RaidState::Extracting);
            bFastFirst = true;
        }
        for (const auto& Player : Players)
            if (Player.Local->IsInRaid() || Player.Local->InventoryRequestPending()
                || !Player.Local->GetLastRaidSummary().Contains(TEXT("EXTRAÇÃO CONFIRMADA"))) return false;
        if (!Bridge.IsSettled()) return false;
        const auto& Items = First.Local->GetInventoryUIItems();
        Test.TestEqual(TEXT("This layout's prize reaches the stash once"), Items.FilterByPredicate([&](const auto& I)
            { return I.Id == RoundPrize && I.Slot >= 100; }).Num(), 1);
        if (Round == 0)
        {
            if (ClientCount == 2) Test.TestTrue(TEXT("The two different routes completed in the expected order"), bFastFirst);
            Go(EPhase::Unlock);
        }
        else
        {
            Test.TestTrue(TEXT("The ammo recipe remains unlocked on later base visits"), First.Local->HasAmmoRecipe());
            Test.TestNull(TEXT("A consumed module does not return on extraction"), ItemWithId(First.Local->GetInventoryUIItems(), Prize));
            Test.TestNull(TEXT("A consumed box does not return on extraction"), ItemWithId(First.Local->GetInventoryUIItems(), AmmoBox));
            Go(EPhase::NextRound);
        }
        return false;
    }
    default:
        return Fail(TEXT("Unexpected raid phase"));
    }
}

bool FTerminalRotationFlow::RunWorkshop(UMarau6Persistence& Bridge, TConstArrayView<FTestPlayer> Players)
{
    auto* PC = Players[0].Local;
    switch (Phase)
    {
    case EPhase::Unlock:
        if (!bSent)
        {
            if (!PC->CanUseWorkshop(EAction::UnlockAmmo)) return false;
            Test.TestFalse(TEXT("Manufacturing is locked before the module is spent"), PC->CanUseWorkshop(EAction::Ammo));
            Revision = PC->InventoryUIRevision();
            PC->UseWorkshop(EAction::UnlockAmmo);
            PC->ServerUseWorkshop(EAction::UnlockAmmo, Revision);
            bSent = true;
            return false;
        }
        if (!PC->HasAmmoRecipe() || PC->InventoryRequestPending() || !Bridge.IsSettled()) return false;
        Test.TestEqual(TEXT("Repeated unlock commits one revision"), PC->InventoryUIRevision(), Revision + 1);
        Test.TestNull(TEXT("Rescuing the recipe spends the awarded module"), ItemWithId(PC->GetInventoryUIItems(), Prize));
        if (ClientCount == 2) Test.TestFalse(TEXT("Second profile keeps its own recipe lock"), Players[1].Local->HasAmmoRecipe());
        Go(EPhase::Craft);
        return false;
    case EPhase::Craft:
        if (!PC->CanUseWorkshop(EAction::Ammo)) return false;
        {
            auto Items = PC->GetInventoryUIItems();
            Items.Sort([](const auto& A, const auto& B) { return A.Slot < B.Slot; });
            for (const auto& Item : Items)
            {
                BeforeCraft.Add(Item.Id);
                if (Item.Kind == EMarau6ItemKind::Scrap && Item.Slot >= 100 && SpentParts.Num() < Marau6Craft::AmmoParts)
                    SpentParts.Add(Item.Id);
            }
        }
        CaptureView(*PC, TEXT("terminal-rotation-solo-workshop.png"), TEXT("terminal-rotation-duo-workshop.png"));
        Revision = PC->InventoryUIRevision();
        PC->UseWorkshop(EAction::Ammo);
        PC->ServerUseWorkshop(EAction::Ammo, Revision);
        Go(EPhase::StowAmmo);
        return false;
    case EPhase::StowAmmo:
    {
        if (PC->InventoryRequestPending() || !Bridge.IsSettled()) return false;
        const auto& Items = PC->GetInventoryUIItems();
        const auto New = Items.FilterByPredicate([&](const auto& Item) { return !BeforeCraft.Contains(Item.Id); });
        if (New.IsEmpty()) return false;
        Test.TestTrue(TEXT("Repeated manufacturing creates one box in a stash slot"),
            New.Num() == 1 && New[0].IsAmmo() && New[0].Slot >= 100);
        Test.TestEqual(TEXT("The recipe commits one revision"), PC->InventoryUIRevision(), Revision + 1);
        for (const auto& Id : SpentParts) Test.TestNull(TEXT("The recipe spent this part"), ItemWithId(Items, Id));
        AmmoBox = New[0].Id;
        PC->ServerBaseMove(New[0].Slot, Marau6Slots::SafeStart);
        Go(EPhase::NextRound);
        return false;
    }
    case EPhase::NextRound:
        if (!Bridge.CanMutate() || !Bridge.IsSettled() || PC->InventoryRequestPending()) return false;
        if (Round == 0 && (!PC->InventoryUIItemAt(Marau6Slots::SafeStart)
            || PC->InventoryUIItemAt(Marau6Slots::SafeStart)->Id != AmmoBox)) return false;
        PC->ServerNextRound();
        ++Round;
        Go(EPhase::ObserveRound);
        return false;
    default:
        return Fail(TEXT("Unexpected workshop phase"));
    }
}

bool FTerminalRotationFlow::VerifyDisconnect(UWorld& World, UMarau6Persistence& Bridge, const FTestPlayer& First)
{
    const auto* Ledger = World.GetSubsystem<UMarau6ItemLedger>();
    if (!Ledger || !Ledger->IsFinalized(DisconnectedOwner) || !Bridge.IsSettled()) return false;
    Test.TestFalse(TEXT("Disconnecting during countdown cannot register an extraction"), Ledger->IsExtracted(DisconnectedOwner));
    if (ClientCount == 2 && (!IsValid(First.Local) || First.Local->IsInRaid())) return false;

    FString Run;
    FParse::Value(FCommandLine::Get(), TEXT("Marau6IntegrationRun="), Run);
    auto Report = MakeShared<FJsonObject>();
    Report->SetStringField(TEXT("run"), Run);
    Report->SetStringField(TEXT("raid"), Raid);
    Report->SetNumberField(TEXT("disconnected"), Protected + 1);
    Report->SetStringField(TEXT("rifle"), DisconnectedRifle.ToString(EGuidFormats::DigitsWithHyphensLower));
    const TCHAR* File = ClientCount == 1 ? TEXT("terminal-rotation-solo-result.json") : TEXT("terminal-rotation-duo-result.json");
    Test.TestTrue(TEXT("Wrote evidence for post-session persistence verification"),
        FFileHelper::SaveStringToFile(UMarau6Persistence::Encode(Report), *(FPaths::ProjectDir() / TEXT("LocalSettings") / File)));
    Log(ClientCount == 2 ? TEXT("disconnect cancelled the interrupted extraction and the other client finished")
        : TEXT("disconnect cancelled the interrupted extraction"));
    return true;
}

bool FTerminalRotationFlow::Update()
{
    const double Now = FPlatformTime::Seconds();
    if (Now - Started > 31. || Now - Began > 210.)
        return Fail(FString::Printf(TEXT("Terminal scenario timed out in phase %u, round %d"), uint32(Phase), Round));
    if (Now < ResumeAt) return false;

    UWorld* Server = nullptr;
    TArray<AMarau6PlayerController*> Locals;
    for (const auto& Context : GEngine->GetWorldContexts())
    {
        UWorld* W = Context.World();
        if (!W || W->WorldType != EWorldType::PIE || !Marau6Arena::IsTerminal(W)) continue;
        if (W->GetNetMode() == NM_DedicatedServer) Server = W;
        else if (auto* PC = W->GetFirstPlayerController<AMarau6PlayerController>(); PC && PC->GetPawn())
            Locals.Add(PC);
    }
    if (!Server) return false;
    auto& Bridge = *Server->GetSubsystem<UMarau6Persistence>();
    FTestPlayer Players[2];
    for (auto* Local : Locals)
        if (const int32 Profile = Local->GetBaseProfile(); Profile > 0 && Profile <= ClientCount) Players[Profile - 1].Local = Local;
    if (Phase == EPhase::DisconnectResult) return VerifyDisconnect(*Server, Bridge, Players[0]);
    if (Locals.Num() != ClientCount) return false;
    if (Phase == EPhase::Select)
    {
        if (!Bridge.CanMutate()) return false;
        for (int32 Index = 0; Index < ClientCount; ++Index) Locals[Index]->ServerSelectProfile(Index + 1);
        Go(EPhase::ObserveRound);
        return false;
    }
    for (TActorIterator<AMarau6PlayerController> It(Server); It; ++It)
        if (const int32 Profile = It->GetBaseProfile(); Profile > 0 && Profile <= ClientCount) Players[Profile - 1].Remote = *It;
    for (int32 Index = 0; Index < ClientCount; ++Index)
        if (!Players[Index].Server() || !Players[Index].Client() || Players[Index].Local->GetBaseJson().IsEmpty()) return false;
    const auto View = MakeArrayView(Players, ClientCount);
    if (Phase == EPhase::ObserveRound) return ObserveRound(*Server, Bridge, View);
    if (Phase >= EPhase::Unlock) return RunWorkshop(Bridge, View);
    return RunRaid(*Server, Bridge, View);
}

bool StartTerminalRotation(FAutomationTestBase& Test, int32 Clients)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("Marau6Integration")))
    {
        Test.AddError(TEXT("Use the isolated Terminal rotation launcher"));
        return false;
    }
    FAutomationEditorCommonUtils::LoadMap(Marau6Arena::MapPath);
    auto* Settings = DuplicateObject(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
    Settings->SetPlayNetMode(PIE_Client);
    Settings->SetPlayNumberOfClients(Clients);
    Settings->SetRunUnderOneProcess(true);
    Settings->NewWindowWidth = 1200;
    Settings->NewWindowHeight = 830;
    FRequestPlaySessionParams Params;
    Params.EditorPlaySettings = Settings;
    Params.bAllowOnlineSubsystem = false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIEForAutomationCommand(Params));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4.f));
    ADD_LATENT_AUTOMATION_COMMAND(FTerminalRotationFlow(Test, Settings, Clients));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.f));
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerminalRotationSoloTest, "EditorLifecycle.TerminalRotationSolo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerminalRotationSoloTest::RunTest(const FString&) { return StartTerminalRotation(*this, 1); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerminalRotationDuoTest, "EditorLifecycle.TerminalRotationDuo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerminalRotationDuoTest::RunTest(const FString&) { return StartTerminalRotation(*this, 2); }

#endif
