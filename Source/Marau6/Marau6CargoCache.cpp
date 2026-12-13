#include "Marau6CargoCache.h"

#include "Marau6Arena.h"

#include "Marau6Character.h"
#include "Marau6InventoryComponent.h"
#include "Marau6ItemLedger.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr double Reach = 250.;

bool HasFreeBackpackSlot(const AMarau6Character& Player)
{
    const auto* Inventory = Player.GetInventory();
    for (int32 Slot = 0; Slot < Marau6Slots::BackpackCount; ++Slot)
    {
        if (!Inventory->ItemAt(Slot)) return true;
    }
    return false;
}
}

AMarau6CargoCache::AMarau6CargoCache()
{
    bReplicates = true;
    SetReplicateMovement(true);
    bAlwaysRelevant = true;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickInterval = .12f;

    Bounds = CreateDefaultSubobject<UBoxComponent>(TEXT("CargoBounds"));
    Bounds->SetBoxExtent(FVector(53, 77, 43));
    Bounds->SetCollisionProfileName(TEXT("BlockAll"));
    Bounds->SetGenerateOverlapEvents(false);
    SetRootComponent(Bounds);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Steel(
        TEXT("/Game/Marau6/Arena/MI_ArenaSteel.MI_ArenaSteel"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Brass(
        TEXT("/Game/Marau6/Arena/MI_ArenaCargo.MI_ArenaCargo"));
    Container = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CargoContainer"));
    Lid = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CargoLid"));
    for (auto* Part : {Container.Get(), Lid.Get()})
    {
        Part->SetupAttachment(Bounds);
        Part->SetStaticMesh(Cube.Object);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCanEverAffectNavigation(false);
    }
    Container->SetMaterial(0, Steel.Object);
    Container->SetRelativeLocation(FVector(0, 0, -6));
    Container->SetRelativeScale3D(FVector(1.03, 1.50, .74));
    Lid->SetMaterial(0, Brass.Object);
    Lid->SetRelativeLocation(FVector(0, 0, 37));
    Lid->SetRelativeScale3D(FVector(1.06, 1.54, .13));

    Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("CargoLabel"));
    Label->SetupAttachment(Bounds);
    Label->SetRelativeLocation(FVector(-56, 0, 14));
    Label->SetRelativeRotation(FRotator(0, 180, 0));
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetWorldSize(13.f);
    Label->SetTextRenderColor(FColor(255, 203, 110));
    Label->SetText(FText::FromString(TEXT("CARGA SELADA")));
    Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

AMarau6CargoCache* AMarau6CargoCache::LookedAt(const AMarau6Character& Player)
{
    if (!Player.CanParticipate() || !Player.GetWorld()) return nullptr;

    const FVector Start = Player.GetPawnViewLocation();
    const FVector End = Start + Player.GetControlRotation().Vector() * Reach;
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(Marau6CargoAim), false, &Player);
    Player.GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Query);
    return Cast<AMarau6CargoCache>(Hit.GetActor());
}

bool AMarau6CargoCache::Eligible(const AMarau6Character& Player) const
{
    return Reward.IsValid() && Player.GetRaidState() == EMarau6RaidState::Active
        && !Player.IsInventoryOpen() && HasFreeBackpackSlot(Player) && LookedAt(Player) == this;
}

bool AMarau6CargoCache::BeginOpening(AMarau6Character& Player)
{
    if (!HasAuthority() || State.bOpened || State.FinishesAt > 0.0 || !Eligible(Player)) return false;

    State.Opener = &Player;
    State.FinishesAt = GetWorld()->GetTimeSeconds() + OpeningSeconds;
    HealthAtStart = Player.GetHealth();
    SetActorTickEnabled(true);
    ForceNetUpdate();
    return true;
}

void AMarau6CargoCache::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!HasAuthority() || GetWorld()->bIsTearingDown) return;

    auto* Player = State.Opener.Get();
    const bool bEligible = IsValid(Player) && Player->GetController()
        && Player->GetHealth() >= HealthAtStart && Eligible(*Player);
    if (bEligible && GetWorld()->GetTimeSeconds() < State.FinishesAt) return;

    if (bEligible)
    {
        auto* Ledger = GetWorld()->GetSubsystem<UMarau6ItemLedger>();
        State.bOpened = Ledger && Ledger->GrantObjective(Player->GetInventory(), Reward);
    }
    State.Opener = nullptr;
    State.FinishesAt = 0.;
    SetActorTickEnabled(false);
    OnRep_State();
    ForceNetUpdate();
}

void AMarau6CargoCache::ResetForRound(FGuid Round, int32 Layout)
{
    if (!HasAuthority() || !Round.IsValid() || Reward == Round) return;

    Reward = Round;
    LayoutIndex = Layout;
    SetActorLocation(Marau6Arena::Layout(Layout).Cargo, false, nullptr, ETeleportType::TeleportPhysics);
    State = FMarau6CargoState();
    SetActorTickEnabled(false);
    OnRep_State();
    ForceNetUpdate();
}

FString AMarau6CargoCache::Prompt(const AMarau6Character& Player) const
{
    if (State.bOpened) return TEXT("CONTÊINER VAZIO");
    if (State.FinishesAt > 0.0)
    {
        if (State.Opener != &Player) return TEXT("OUTRO JOGADOR ABRINDO");
        const auto* GameState = GetWorld()->GetGameState();
        const double Now = GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
        return FString::Printf(TEXT("ABRINDO CARGA %.1fs"), FMath::Max(0., State.FinishesAt - Now));
    }
    return HasFreeBackpackSlot(Player) ? TEXT("ABRIR CARGA SELADA") : TEXT("MOCHILA CHEIA");
}

void AMarau6CargoCache::OnRep_State()
{
    if (Lid)
    {
        Lid->SetRelativeLocation(State.bOpened ? FVector(45, 0, 65) : FVector(0, 0, 37));
        Lid->SetRelativeRotation(State.bOpened ? FRotator(0, 0, 64) : FRotator::ZeroRotator);
    }
    if (Label)
    {
        Label->SetText(FText::FromString(State.bOpened ? TEXT("CARGA VAZIA") : TEXT("CARGA SELADA")));
    }
}

void AMarau6CargoCache::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMarau6CargoCache, State);
    DOREPLIFETIME(AMarau6CargoCache, LayoutIndex);
}
