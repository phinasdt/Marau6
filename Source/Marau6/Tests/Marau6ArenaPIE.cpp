#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Marau6Arena.h"
#include "Marau6Character.h"
#include "Marau6DestructibleSection.h"
#include "Marau6Destruction.h"
#include "Marau6ExtractionZone.h"
#include "Marau6InventoryComponent.h"
#include "Marau6LootActor.h"
#include "Marau6Persistence.h"
#include "Marau6PlayerController.h"

#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/TargetPoint.h"
#include "Engine/DamageEvents.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "Serialization/JsonSerializer.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "UnrealClient.h"

namespace
{
const FName Patio(TEXT("A | PÁTIO"));
const FName Shelter(TEXT("B | ABRIGO"));
const FVector LootSites[] = {FVector(-640, -730, 27), FVector(3770, 960, 25)};

AMarau6ExtractionZone* FindSite(UWorld& World, FName Name)
{
    for (TActorIterator<AMarau6ExtractionZone> It(&World); It; ++It)
    {
        if (It->GetSiteName() == Name) return *It;
    }
    return nullptr;
}

AMarau6LootActor* FindAuthoredLoot(UWorld& World, FVector Site)
{
    for (TActorIterator<AMarau6LootActor> It(&World); It; ++It)
    {
        if (It->GetItem().Id.IsValid() && It->GetActorLocation().Equals(Site, 3.)) return *It;
    }
    return nullptr;
}

ATargetPoint* FindMarker(UWorld& World, FName Tag)
{
    for (TActorIterator<ATargetPoint> It(&World); It; ++It)
    {
        if (It->ActorHasTag(Tag)) return *It;
    }
    return nullptr;
}

bool Blocked(UWorld& World, FVector From, FVector To)
{
    FHitResult Hit;
    return World.LineTraceSingleByChannel(Hit, From, To, ECC_Visibility);
}

int32 BaseCopies(const AMarau6PlayerController& PC, FGuid Item)
{
    TSharedPtr<FJsonObject> State;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PC.GetBaseJson()), State) || !State)
    {
        return 0;
    }
    int32 Count = 0;
    for (const TSharedPtr<FJsonValue>& Entry : State->GetArrayField(TEXT("items")))
    {
        FGuid EntryId;
        if (FGuid::Parse(Entry->AsObject()->GetStringField(TEXT("id")), EntryId) && Item == EntryId)
        {
            ++Count;
        }
    }
    return Count;
}

class FTerminalRaidFlow : public IAutomationLatentCommand
{
public:
    FTerminalRaidFlow(FAutomationTestBase& InTest, ULevelEditorPlaySettings* InSettings, bool bInSolo)
        : Test(InTest), Settings(InSettings), bSolo(bInSolo) {}

    bool Update() override;

private:
    enum class EPhase
    {
        Ready, Profiles, Entry, StartRoute, Walking, Collect, ConfirmLoot,
        ViewTriagem, ViewPatio, ViewShelter, FirstCountdown, CancelCountdown, ConfirmCountdown, Result, NewRound, Restored
    };

    bool Fail(const FString& Reason)
    {
        Test.AddError(Reason);
        return true;
    }

    void Step(EPhase Phase)
    {
        Current = Phase;
        EnteredPhaseAt = FPlatformTime::Seconds();
    }

    void Report(const TCHAR* Message)
    {
        UE_LOG(LogTemp, Display, TEXT("MARAU6_ARENA route=%c %s"), RouteIndex == 0 ? 'A' : 'B', Message);
    }

    bool VerifyArena(UWorld& World);
    void Capture(AMarau6PlayerController& PC, const TCHAR* Label);
    void Walk(TArray<FVector> InGoals, EPhase After);
    bool UpdateWalk(UWorld& World, AMarau6Character& Authority, AMarau6Character& Player);
    bool TickRaid(UWorld& World, UMarau6Persistence& Persistence,
        TConstArrayView<AMarau6PlayerController*> Local, TConstArrayView<AMarau6PlayerController*> Remote);

    FAutomationTestBase& Test;
    TStrongObjectPtr<ULevelEditorPlaySettings> Settings;
    const bool bSolo;
    const bool bRender = FParse::Param(FCommandLine::Get(), TEXT("Marau6ArenaRender"));
    EPhase Current = EPhase::Ready;
    EPhase AfterWalk = EPhase::Ready;
    int32 RouteIndex = 0;
    int32 EntryIndex = 0;
    int32 NextCorner = 0;
    int32 PickupRetries = 0;
    uint8 VisitedSectors = 0;
    double EnteredPhaseAt = FPlatformTime::Seconds();
    double StartTime = EnteredPhaseAt;
    bool bRequestedEntry = false;
    TArray<FVector> Goals;
    TArray<FVector> Corners;
    FString InitialRound;
    FGuid Collected[2];
};

bool FTerminalRaidFlow::VerifyArena(UWorld& World)
{
    auto* Near = FindSite(World, Patio);
    auto* Far = FindSite(World, Shelter);
    auto* PatioLookout = FindMarker(World, TEXT("Marau6ArenaPatioLookout"));
    auto* ShelterLookout = FindMarker(World, TEXT("Marau6ArenaShelterLookout"));
    if (!Near || !Far || !PatioLookout || !ShelterLookout)
    {
        Test.AddError(TEXT("The Terminal requires two named exits and their lookout points"));
        return false;
    }
    int32 ExitCount = 0;
    for (TActorIterator<AMarau6ExtractionZone> It(&World); It; ++It) ++ExitCount;
    Test.TestEqual(TEXT("Exactly two extraction zones"), ExitCount, 2);

    FNavLocation Start;
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    if (!Nav || !Nav->ProjectPointToNavigation(FVector(-4260, 0, 0), Start, FVector(120, 120, 160)))
    {
        Test.AddError(TEXT("Hangar entry must be navigable"));
        return false;
    }
    const auto RouteLength = [&](const AMarau6ExtractionZone* Zone)
    {
        auto* Path = UNavigationSystemV1::FindPathToLocationSynchronously(&World, Start.Location, Zone->GetActorLocation());
        return Path && Path->IsValid() && !Path->IsPartial() ? Path->GetPathLength() : -1.;
    };
    const double NearLength = RouteLength(Near);
    const double FarLength = RouteLength(Far);
    Test.TestTrue(TEXT("Both exits have complete routes and B is at least 50% farther"),
        NearLength > 0 && FarLength > NearLength * 1.5);
    UE_LOG(LogTemp, Display, TEXT("MARAU6_ARENA distance_a=%.1fm distance_b=%.1fm"),
        NearLength / 100., FarLength / 100.);

    const FVector Eye(0, 0, 145);
    Test.TestFalse(TEXT("Patio is exposed from the cargo lookout"),
        Blocked(World, PatioLookout->GetActorLocation(), Near->GetActorLocation() + Eye));
    Test.TestTrue(TEXT("Shelter protects its extraction volume from the terminal lookout"),
        Blocked(World, ShelterLookout->GetActorLocation(), Far->GetActorLocation() + Eye));

    AMarau6DestructibleSection* BridgeWall = nullptr;
    for (TActorIterator<AMarau6DestructibleSection> It(&World); It; ++It)
    {
        if (It->GetBarrierIndex() == 0) BridgeWall = *It;
    }
    if (!Test.TestNotNull(TEXT("Authored panel at the Hangar and Triagem boundary"), BridgeWall)) return false;
    Test.TestEqual(TEXT("Three registered authored walls"), World.GetSubsystem<UMarau6Destruction>()->GetWallCount(), 3);
    const FVector Center = BridgeWall->GetActorLocation();
    const FVector Span(120, 0, 0);
    Test.TestTrue(TEXT("Intact panel blocks the sightline across sectors"), Blocked(World, Center - Span, Center + Span));
    FHitResult Hit(BridgeWall, nullptr, Center - FVector(10, 0, 0), FVector(-1, 0, 0));
    const FPointDamageEvent Shot(25.f, Hit, FVector::ForwardVector, nullptr);
    for (int32 ShotIndex = 0; ShotIndex < 4; ++ShotIndex) BridgeWall->TakeDamage(25.f, Shot, nullptr, nullptr);
    Test.TestFalse(TEXT("Four strikes open a real line of sight across sectors"),
        Blocked(World, Center - Span, Center + Span));
    const FVector Offset(0, 95, 0);
    Test.TestTrue(TEXT("Unhit area still blocks next to the opening"),
        Blocked(World, Center + Offset - Span, Center + Offset + Span));
    BridgeWall->ResetWall();
    return true;
}

void FTerminalRaidFlow::Capture(AMarau6PlayerController& PC, const TCHAR* Label)
{
    if (!bRender || !PC.GetLocalPlayer() || !PC.GetLocalPlayer()->ViewportClient) return;
    auto* Viewport = PC.GetLocalPlayer()->ViewportClient->Viewport;
    if (!Viewport) return;
    TArray<FColor> Pixels;
    if (!Viewport->ReadPixels(Pixels)) return;
    const FIntPoint Size = Viewport->GetSizeXY();
    TArray<uint8> Png;
    FImageUtils::CompressImageArray(Size.X, Size.Y, Pixels, Png);
    const FString Name = FString::Printf(TEXT("arena-%s-%s.png"), bSolo ? TEXT("solo") : TEXT("duo"), Label);
    FFileHelper::SaveArrayToFile(Png, *(FPaths::ProjectDir() / TEXT("LocalSettings") / Name));
}

void FTerminalRaidFlow::Walk(TArray<FVector> InGoals, EPhase After)
{
    Goals = MoveTemp(InGoals);
    Corners.Reset();
    AfterWalk = After;
    Step(EPhase::Walking);
}

bool FTerminalRaidFlow::UpdateWalk(UWorld& World, AMarau6Character& Authority, AMarau6Character& Player)
{
    if (Goals.IsEmpty())
    {
        Step(AfterWalk);
        return false;
    }
    constexpr double Reach = 59.;
    const FVector ServerPosition = Authority.GetActorLocation();
    const FVector Goal = Goals[0];
    if (FVector::DistSquared2D(ServerPosition, Goal) < FMath::Square(Reach))
    {
        Goals.RemoveAt(0);
        Corners.Reset();
        return false;
    }
    if (Corners.IsEmpty())
    {
        auto* Path = UNavigationSystemV1::FindPathToLocationSynchronously(
            &World, Authority.GetNavAgentLocation(), Goal);
        if (!Path || !Path->IsValid() || Path->IsPartial() || Path->PathPoints.Num() < 2)
        {
            return Fail(FString::Printf(TEXT("No complete walk from %s to %s"), *ServerPosition.ToString(), *Goal.ToString()));
        }
        Corners = Path->PathPoints;
        NextCorner = 1;
    }
    if (NextCorner < Corners.Num() - 1 &&
        FVector::DistSquared2D(ServerPosition, Corners[NextCorner]) < FMath::Square(Reach))
    {
        ++NextCorner;
    }

    const FVector Delta = Corners[NextCorner] - Player.GetActorLocation();
    const FVector Direction = Delta.GetSafeNormal2D();
    if (!Direction.IsNearlyZero())
    {
        Player.GetController()->SetControlRotation(Direction.Rotation());
        Player.AddMovementInput(Direction, FMath::Clamp(Delta.Size2D() / 115., .4, 1.), true);
    }
    return false;
}

bool FTerminalRaidFlow::TickRaid(UWorld& World, UMarau6Persistence& Persistence,
    TConstArrayView<AMarau6PlayerController*> Local, TConstArrayView<AMarau6PlayerController*> Remote)
{
    if (Current == EPhase::Entry)
    {
        if (Remote[EntryIndex]->IsInRaid())
        {
            bRequestedEntry = false;
            if (++EntryIndex == Local.Num()) Step(EPhase::StartRoute);
        }
        else if (!bRequestedEntry && Persistence.CanMutate())
        {
            Local[EntryIndex]->ServerEnterRaid();
            bRequestedEntry = true;
        }
        return false;
    }

    const int32 Index = bSolo ? 0 : RouteIndex;
    AMarau6PlayerController& ClientPC = *Local[Index];
    AMarau6PlayerController& ServerPC = *Remote[Index];
    auto* ClientPawn = Cast<AMarau6Character>(ClientPC.GetPawn());
    auto* ServerPawn = Cast<AMarau6Character>(ServerPC.GetPawn());
    if (!ClientPawn || !ServerPawn) return false;

    const FName Site = RouteIndex == 0 ? Patio : Shelter;
    auto* Zone = FindSite(World, Site);
    if (!Zone) return Fail(TEXT("Named extraction disappeared"));
    const FVector ExitLocation = Zone->GetActorLocation();
    const FVector LootSite = Marau6Arena::Layout(Persistence.GetTerminalLayout()).LootLocation(LootSites[RouteIndex]);

    if (ServerPawn->CanParticipate())
    {
        const double X = ServerPawn->GetActorLocation().X;
        const uint8 Sector = X < -1600. ? 1 : X < 1600. ? 2 : 4;
        VisitedSectors |= Sector;
    }

    switch (Current)
    {
    case EPhase::StartRoute:
    {
        if (!ClientPC.IsInRaid() || !ClientPawn->CanParticipate()) return false;
        const FVector Position = ServerPawn->GetActorLocation();
        Test.TestTrue(TEXT("Entry spawns inside the protected Hangar"), Position.X < -3500.);
        const FVector NearLoot(LootSite.X - 145., LootSite.Y - 30., 0.);
        const TArray<FVector> Route = RouteIndex == 0
            ? TArray<FVector>{FVector(-2180, -2210, 0), FVector(-1260, -1990, 0), NearLoot}
            : TArray<FVector>{FVector(-2180, 2210, 0), FVector(-840, 2180, 0), FVector(2200, 2180, 0), NearLoot};
        if (RouteIndex == 0 && ClientPawn->GetActorLocation().X < -3500.) Capture(ClientPC, TEXT("hangar"));
        Report(TEXT("entered Hangar and started walking"));
        Walk(Route, EPhase::Collect);
        return false;
    }
    case EPhase::Walking:
        return UpdateWalk(World, *ServerPawn, *ClientPawn);
    case EPhase::Collect:
    {
        AMarau6LootActor* Loot = FindAuthoredLoot(*ClientPawn->GetWorld(), LootSite);
        AMarau6LootActor* ServerLoot = FindAuthoredLoot(World, LootSite);
        if (!Loot || !ServerLoot || ClientPawn->GetVelocity().Size2D() > 12.
            || ServerPawn->GetVelocity().Size2D() > 12.) return false;

        ClientPC.SetControlRotation((Loot->GetActorLocation() - ClientPawn->GetPawnViewLocation()).Rotation());
        ServerPC.SetControlRotation((ServerLoot->GetActorLocation() - ServerPawn->GetPawnViewLocation()).Rotation());
        if (ServerPawn->GetInventory()->LookedAtLoot() != ServerLoot
            || ClientPawn->GetInventory()->LookedAtLoot() != Loot)
        {
            return false;
        }
        Collected[RouteIndex] = Loot->GetItem().Id;
        ClientPawn->GetInventory()->ServerPickup(Loot, Collected[RouteIndex]);
        Step(EPhase::ConfirmLoot);
        return false;
    }
    case EPhase::ConfirmLoot:
    {
        const auto& Items = ClientPawn->GetInventory()->GetSnapshot().Items;
        if (!Items.ContainsByPredicate([&](const auto& Item) { return Item.Id == Collected[RouteIndex]; }))
        {
            if (FPlatformTime::Seconds() - EnteredPhaseAt > 2.0 && FindAuthoredLoot(World, LootSite))
            {
                if (++PickupRetries > 2)
                {
                    return Fail(FString::Printf(TEXT("Loot pickup was rejected after the player stopped at %s"),
                        *ServerPawn->GetActorLocation().ToString()));
                }
                Step(EPhase::Collect);
            }
            return false;
        }
        PickupRetries = 0;
        Test.TestEqual(TEXT("Walking reached the intended sectors"), VisitedSectors, uint8(RouteIndex == 0 ? 3 : 7));
        Report(TEXT("collected map loot with the gameplay RPC"));
        if (bRender && RouteIndex == 0)
        {
            ClientPC.SetControlRotation(FRotator(2, 67, 0));
            Step(EPhase::ViewTriagem);
        }
        else if (bRender)
        {
            Walk({ExitLocation - FVector(0, 840, 0)}, EPhase::ViewShelter);
        }
        else
        {
            Walk({RouteIndex == 0 ? ExitLocation : ExitLocation - FVector(0, 375, 0)}, EPhase::FirstCountdown);
        }
        return false;
    }
    case EPhase::ViewTriagem:
        if (FPlatformTime::Seconds() - EnteredPhaseAt < .4) return false;
        Capture(ClientPC, TEXT("triagem"));
        Walk({ExitLocation}, EPhase::FirstCountdown);
        return false;
    case EPhase::ViewShelter:
        ClientPC.SetControlRotation(FRotator(3, 90, 0));
        if (FPlatformTime::Seconds() - EnteredPhaseAt < .4) return false;
        Capture(ClientPC, TEXT("saida-b"));
        Walk({ExitLocation - FVector(0, 375, 0)}, EPhase::FirstCountdown);
        return false;
    case EPhase::FirstCountdown:
        if (Zone->RequiresPanel())
        {
            if (!Zone->IsOpen())
            {
                ClientPC.SetControlRotation((Zone->GetPanelLocation() - ClientPawn->GetPawnViewLocation()).Rotation());
                ServerPC.SetControlRotation((Zone->GetPanelLocation() - ServerPawn->GetPawnViewLocation()).Rotation());
                if (AMarau6ExtractionZone::LookedAtPanel(*ClientPawn)) ClientPawn->ServerActivateExtraction();
                return false;
            }
            if (!Zone->ContainsCharacter(ServerPawn))
            {
                Walk({ExitLocation}, EPhase::FirstCountdown);
                return false;
            }
        }
        if (ClientPawn->GetRaidState() != EMarau6RaidState::Extracting) return false;
        Test.TestEqual(TEXT("Countdown names the correct exit on the owning client"), ClientPawn->GetExtractionSite(), Site);
        if (RouteIndex == 0)
        {
            Walk({ExitLocation - FVector(500, 0, 0)}, EPhase::CancelCountdown);
            return false;
        }
        Capture(ClientPC, TEXT("abrigo-interior"));
        Step(EPhase::Result);
        return false;
    case EPhase::CancelCountdown:
        if (ClientPawn->GetRaidState() != EMarau6RaidState::Active) return false;
        Test.TestTrue(TEXT("Leaving the zone clears the replicated site"), ClientPawn->GetExtractionSite().IsNone());
        Report(TEXT("left the patio and cancelled the first countdown"));
        if (bRender)
        {
            Step(EPhase::ViewPatio);
        }
        else
        {
            Walk({ExitLocation}, EPhase::ConfirmCountdown);
        }
        return false;
    case EPhase::ViewPatio:
        ClientPC.SetControlRotation(FRotator(4, 0, 0));
        if (FPlatformTime::Seconds() - EnteredPhaseAt < .4) return false;
        Capture(ClientPC, TEXT("saida-a"));
        Walk({ExitLocation}, EPhase::ConfirmCountdown);
        return false;
    case EPhase::ConfirmCountdown:
        if (ClientPawn->GetRaidState() != EMarau6RaidState::Extracting) return false;
        Test.TestTrue(TEXT("Reentry starts a fresh countdown"), ServerPawn->GetExtractionSecondsRemaining() > Zone->GetHoldSeconds() - 1.2f);
        Test.TestEqual(TEXT("Reentry shows Patio"), ClientPawn->GetExtractionSite(), Patio);
        Step(EPhase::Result);
        return false;
    case EPhase::Result:
    {
        if (ClientPC.IsInRaid() || !Persistence.IsSettled() || BaseCopies(ClientPC, Collected[RouteIndex]) == 0)
        {
            return false;
        }
        Test.TestEqual(TEXT("Extracted map item is kept exactly once"), BaseCopies(ClientPC, Collected[RouteIndex]), 1);
        Report(TEXT("extracted and confirmed unique loot in the base"));
        if (!bSolo && RouteIndex == 0)
        {
            Test.TestTrue(TEXT("B remains active after A extracts"), Remote[1]->IsInRaid());
            Test.TestEqual(TEXT("A extracting leaves the same round active"), Persistence.GetRoundId(), InitialRound);
            RouteIndex = 1;
            VisitedSectors = 0;
            Step(EPhase::StartRoute);
        }
        else
        {
            Step(EPhase::NewRound);
        }
        return false;
    }
    case EPhase::NewRound:
        if (!Persistence.CanMutate()) return false;
        InitialRound = Persistence.GetRoundId();
        ClientPC.ServerNextRound();
        Step(EPhase::Restored);
        return false;
    case EPhase::Restored:
    {
        if (InitialRound == Persistence.GetRoundId() || !Persistence.CanMutate()) return false;
        for (int32 LootIndex = 0; LootIndex < 2; ++LootIndex)
        {
            auto* Fresh = FindAuthoredLoot(World,
                Marau6Arena::Layout(Persistence.GetTerminalLayout()).LootLocation(LootSites[LootIndex]));
            Test.TestNotNull(TEXT("The new round restores an authored loot position"), Fresh);
            if (Fresh && Collected[LootIndex].IsValid())
            {
                Test.TestNotEqual(TEXT("New world loot has a fresh identity"), Fresh->GetItem().Id, Collected[LootIndex]);
            }
        }
        if (bSolo && RouteIndex == 0)
        {
            RouteIndex = 1;
            VisitedSectors = 0;
            EntryIndex = 0;
            Step(EPhase::Entry);
            return false;
        }
        Report(TEXT("new round restored map loot"));
        return true;
    }
    default:
        return Fail(TEXT("Unexpected arena test phase"));
    }
}

bool FTerminalRaidFlow::Update()
{
    const double Now = FPlatformTime::Seconds();
    if (Now - StartTime > 165. || Now - EnteredPhaseAt > 65.)
    {
        return Fail(FString::Printf(TEXT("Terminal timed out in phase %d, route %d, goals %d, corner %d"),
            int32(Current), RouteIndex, Goals.Num(), NextCorner));
    }
    UWorld* Server = nullptr;
    TArray<AMarau6PlayerController*> Local;
    for (const FWorldContext& Context : GEngine->GetWorldContexts())
    {
        UWorld* World = Context.World();
        if (!World || World->WorldType != EWorldType::PIE || !Marau6Arena::IsTerminal(World)) continue;
        if (World->GetNetMode() == NM_DedicatedServer) Server = World;
        else if (auto* PC = World->GetFirstPlayerController<AMarau6PlayerController>())
        {
            if (PC->IsLocalController() && PC->GetPawn()) Local.Add(PC);
        }
    }
    if (!Server || Local.Num() != (bSolo ? 1 : 2)) return false;
    auto& Persistence = *Server->GetSubsystem<UMarau6Persistence>();

    if (Current == EPhase::Ready)
    {
        if (!Persistence.CanMutate()) return false;
        for (auto* PC : Local)
        {
            if (!FindSite(*PC->GetWorld(), Patio) || !FindSite(*PC->GetWorld(), Shelter)) return false;
        }
        if (!VerifyArena(*Server)) return true;
        InitialRound = Persistence.GetRoundId();
        for (int32 Index = 0; Index < Local.Num(); ++Index) Local[Index]->ServerSelectProfile(Index + 1);
        Step(EPhase::Profiles);
        return false;
    }
    AMarau6PlayerController* Remote[2] = {};
    for (TActorIterator<AMarau6PlayerController> It(Server); It; ++It)
    {
        const int32 Profile = It->GetBaseProfile();
        if (Profile >= 1 && Profile <= Local.Num()) Remote[Profile - 1] = *It;
    }
    for (int32 Index = 0; Index < Local.Num(); ++Index)
    {
        if (!Remote[Index]) return false;
    }
    if (Current == EPhase::Profiles)
    {
        for (const AMarau6PlayerController* PC : Local)
        {
            if (PC->GetBaseJson().IsEmpty()) return false;
        }
        Step(EPhase::Entry);
        return false;
    }
    return TickRaid(*Server, Persistence, Local, MakeArrayView(Remote, Local.Num()));
}

bool StartTerminalTest(FAutomationTestBase& Test, bool bSolo)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("Marau6Integration")))
    {
        Test.AddError(TEXT("Run using the local arena integration mode."));
        return false;
    }
    FAutomationEditorCommonUtils::LoadMap(Marau6Arena::MapPath);
    auto* Settings = DuplicateObject(GetMutableDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
    Settings->SetPlayNetMode(PIE_Client);
    Settings->SetPlayNumberOfClients(bSolo ? 1 : 2);
    Settings->SetRunUnderOneProcess(true);
    Settings->NewWindowWidth = 1200;
    Settings->NewWindowHeight = 800;
    FRequestPlaySessionParams Params;
    Params.EditorPlaySettings = Settings;
    Params.bAllowOnlineSubsystem = false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIEForAutomationCommand(Params));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4));
    ADD_LATENT_AUTOMATION_COMMAND(FTerminalRaidFlow(Test, Settings, bSolo));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2));
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerminalSoloTest, "EditorLifecycle.TerminalSolo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerminalSoloTest::RunTest(const FString&) { return StartTerminalTest(*this, true); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerminalDuoTest, "EditorLifecycle.TerminalDuo",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerminalDuoTest::RunTest(const FString&) { return StartTerminalTest(*this, false); }
#endif
