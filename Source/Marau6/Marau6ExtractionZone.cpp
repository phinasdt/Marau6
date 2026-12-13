#include "Marau6ExtractionZone.h"
#include "Marau6Character.h"
#include "Marau6Arena.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

AMarau6ExtractionZone::AMarau6ExtractionZone()
{
    PrimaryActorTick.bCanEverTick = false;
    bReplicates = true;
    bAlwaysRelevant = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    Bounds = CreateDefaultSubobject<UBoxComponent>(TEXT("ExtractionBounds"));
    Bounds->SetupAttachment(GetRootComponent());
    Bounds->SetRelativeLocation(FVector(0,0,150));
    Bounds->SetBoxExtent(FVector(180,180,150));
    Bounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Bounds->SetGenerateOverlapEvents(false);
    FloorMarker = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FloorMarker"));
    FloorMarker->SetupAttachment(GetRootComponent());
    FloorMarker->SetRelativeLocation(FVector(0,0,2));
    FloorMarker->SetRelativeScale3D(FVector(3.6f,3.6f,.025f));
    FloorMarker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FloorMarker->SetGenerateOverlapEvents(false);
    FloorMarker->SetCanEverAffectNavigation(false);
    FloorMarker->SetCastShadow(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterial> Material(TEXT("/Game/Marau6/Effects/M_ExtractionZone.M_ExtractionZone"));
    FloorMarker->SetStaticMesh(Cube.Object);
    OpenFloor = Material.Object;
    FloorMarker->SetMaterial(0, OpenFloor);
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Amber(
        TEXT("/Game/Marau6/Arena/MI_ArenaCargo.MI_ArenaCargo"));
    LockedFloor = Amber.Object;
    Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ExtractionLabel"));
    Label->SetupAttachment(GetRootComponent());
    Label->SetRelativeLocation(FVector(0,0,235));
    Label->SetText(FText::FromString(TEXT("EXTRACAO\nPERMANECA NA AREA")));
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetWorldSize(25.f);
    Label->SetTextRenderColor(FColor::Green);
    Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    PanelBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("ShelterPanelBounds"));
    PanelBounds->SetupAttachment(GetRootComponent());
    PanelBounds->SetRelativeLocation(FVector(262, -132, 108));
    PanelBounds->SetBoxExtent(FVector(15, 28, 29));
    PanelBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
    PanelBounds->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    PanelBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PanelBounds->SetGenerateOverlapEvents(false);
    PanelBounds->SetCanEverAffectNavigation(false);
    PanelMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShelterPanelHousing"));
    PanelMesh->SetupAttachment(PanelBounds);
    PanelMesh->SetStaticMesh(Cube.Object);
    PanelMesh->SetRelativeScale3D(FVector(.28, .55, .57));
    PanelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PanelMesh->SetCanEverAffectNavigation(false);
    PanelMesh->SetVisibility(false);
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Steel(
        TEXT("/Game/Marau6/Arena/MI_ArenaSteel.MI_ArenaSteel"));
    PanelMesh->SetMaterial(0, Steel.Object);
    PanelStand = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShelterPanelStand"));
    PanelStand->SetupAttachment(PanelBounds);
    PanelStand->SetStaticMesh(Cube.Object);
    PanelStand->SetMaterial(0, Steel.Object);
    PanelStand->SetRelativeLocation(FVector(0, 0, -60));
    PanelStand->SetRelativeScale3D(FVector(.14, .22, .94));
    PanelStand->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PanelStand->SetCanEverAffectNavigation(false);
    PanelStand->SetVisibility(false);

    PanelLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("ShelterPanelSign"));
    PanelLabel->SetupAttachment(PanelBounds);
    PanelLabel->SetRelativeLocation(FVector(16, 0, 0));
    PanelLabel->SetHorizontalAlignment(EHTA_Center);
    PanelLabel->SetVerticalAlignment(EVRTA_TextCenter);
    PanelLabel->SetWorldSize(13.f);
    PanelLabel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    PanelLabel->SetVisibility(false);
}

void AMarau6ExtractionZone::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    SetSiteName(SiteName);
}

void AMarau6ExtractionZone::SetSiteName(FName Name)
{
    SiteName = Name;
    Label->SetText(FText::FromString(Name.IsNone()
        ? TEXT("EXTRACAO\nPERMANECA NA AREA")
        : Name.ToString() + TEXT("\nPERMANECA NA AREA")));
}

void AMarau6ExtractionZone::BeginPlay()
{
    Super::BeginPlay();
    static const FName Patio(TEXT("A | PÁTIO"));
    static const FName Shelter(TEXT("B | ABRIGO"));
    bTerminalExit = Marau6Arena::IsTerminal(GetWorld()) && (SiteName == Patio || SiteName == Shelter);
    bRequiresPanel = bTerminalExit && SiteName == Shelter;
    if (bRequiresPanel) PanelBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    RefreshSignals();
}

float AMarau6ExtractionZone::GetHoldSeconds() const
{
    return bTerminalExit ? (bRequiresPanel ? 8.f : 3.f) : HoldSeconds;
}

FVector AMarau6ExtractionZone::GetPanelLocation() const
{
    return PanelBounds->GetComponentLocation();
}

FString AMarau6ExtractionZone::GetRouteStatus() const
{
    return IsOpen() ? FString::Printf(TEXT("%s  ·  %.0fs"), *SiteName.ToString(), GetHoldSeconds())
        : SiteName.ToString() + TEXT("  ·  ACIONE O PAINEL");
}

AMarau6ExtractionZone* AMarau6ExtractionZone::LookedAtPanel(const AMarau6Character& Character)
{
    if (!Character.CanParticipate() || Character.IsInventoryOpen() || !Character.GetWorld()) return nullptr;

    const FVector Start = Character.GetPawnViewLocation();
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(Marau6PanelAim), false, &Character);
    Character.GetWorld()->LineTraceSingleByChannel(Hit, Start, Start + Character.GetControlRotation().Vector() * 240.f,
        ECC_Visibility, Query);
    auto* Zone = Cast<AMarau6ExtractionZone>(Hit.GetActor());
    return Zone && Zone->RequiresPanel() && Hit.GetComponent() == Zone->PanelBounds ? Zone : nullptr;
}

void AMarau6ExtractionZone::ActivatePanel(const AMarau6Character& Character)
{
    if (!HasAuthority() || IsOpen() || Character.GetRaidState() != EMarau6RaidState::Active
        || !Character.GetController() || LookedAtPanel(Character) != this) return;

    bPanelActivated = true;
    RefreshSignals();
    ForceNetUpdate();
}

void AMarau6ExtractionZone::ResetForRound()
{
    if (!HasAuthority() || !bPanelActivated) return;
    bPanelActivated = false;
    RefreshSignals();
    ForceNetUpdate();
}

void AMarau6ExtractionZone::RefreshSignals()
{
    if (!bTerminalExit) return;

    const FColor Signal = IsOpen() ? FColor(147, 255, 194) : FColor(255, 196, 111);
    if (FloorMarker) FloorMarker->SetMaterial(0, IsOpen() ? OpenFloor : LockedFloor);
    if (Label)
    {
        Label->SetText(FText::FromString(IsOpen()
            ? FString::Printf(TEXT("PERMANEÇA NA ÁREA · %.0fs"), GetHoldSeconds()) : TEXT("ACIONE O PAINEL NO ABRIGO")));
        Label->SetWorldSize(22.f);
        Label->SetTextRenderColor(Signal);
        Label->SetVisibility(true);
    }
    if (PanelMesh) PanelMesh->SetVisibility(bRequiresPanel);
    if (PanelStand) PanelStand->SetVisibility(bRequiresPanel);
    if (PanelLabel && bRequiresPanel)
    {
        PanelLabel->SetVisibility(true);
        PanelLabel->SetTextRenderColor(Signal);
        PanelLabel->SetText(FText::FromString(IsOpen() ? TEXT("ATIVO") : TEXT("PAINEL\nE")));
    }
}

void AMarau6ExtractionZone::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMarau6ExtractionZone, bPanelActivated);
}

bool AMarau6ExtractionZone::ContainsCharacter(const AMarau6Character* Character) const
{
    if (!IsValid(Character) || IsActorBeingDestroyed()) return false;
    // Require the whole capsule to fit; touching an edge is not enough.
    const FTransform Transform = Bounds->GetComponentTransform();
    const FVector Scale = Transform.GetScale3D().GetAbs();
    if (Scale.GetMin() <= KINDA_SMALL_NUMBER) return false;
    const FVector Local = Transform.InverseTransformPosition(Character->GetActorLocation()).GetAbs();
    const float Radius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
    const float Height = Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Extent = Bounds->GetUnscaledBoxExtent();
    return Local.X + Radius / Scale.X <= Extent.X
        && Local.Y + Radius / Scale.Y <= Extent.Y
        && Local.Z + Height / Scale.Z <= Extent.Z;
}
