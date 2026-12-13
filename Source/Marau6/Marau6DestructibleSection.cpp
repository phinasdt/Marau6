#include "Marau6DestructibleSection.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr float WallResistance = 100.f;
constexpr int32 ClusterRadius = 20;
constexpr int32 OpeningRadius = 32;
constexpr int32 WallBandHeight = 4;
constexpr int32 MaxWallImpacts = 512;
constexpr double CubeSize = 100.0;

struct FWallSpan
{
    int32 Left;
    int32 Right;
    int32 Bottom;
    int32 Top;
};

int32 Marau6OpeningHalfWidth(FIntPoint Center, int32 Bottom, int32 Top)
{
    const int32 Offset = (Bottom + Top) / 2 - Center.Y;
    if (FMath::Abs(Offset) >= OpeningRadius)
    {
        return 0;
    }

    // Sample a broken edge in narrow horizontal bands. Both render and collision
    // use the same outline, with round corners and small irregularities.
    const int32 Variation[] = {0, 2, -2, 1, -1, 1, -2};
    const int32 Band = (Bottom + AMarau6DestructibleSection::HalfHeight) / WallBandHeight;
    return FMath::FloorToInt(FMath::Sqrt(double(OpeningRadius * OpeningRadius - Offset * Offset))) +
        Variation[Band % UE_ARRAY_COUNT(Variation)];
}

TArray<FWallSpan> Marau6SolidSpans(const TArray<FIntPoint>& Openings)
{
    const int32 Width = AMarau6DestructibleSection::HalfWidth;
    const int32 Height = AMarau6DestructibleSection::HalfHeight;
    TArray<FWallSpan> Spans;
    if (Openings.IsEmpty())
    {
        Spans.Add({-Width, Width, -Height, Height});
        return Spans;
    }

    // Merge overlapping holes in each band. Merge any matching solid span
    // vertically so untouched parts of the wall stay a single surface.
    TArray<int32> PreviousBand;
    for (int32 Bottom = -Height; Bottom < Height; Bottom += WallBandHeight)
    {
        const int32 Top = Bottom + WallBandHeight;
        TArray<FIntPoint> Gaps;
        for (const FIntPoint Center : Openings)
        {
            const int32 HalfGap = Marau6OpeningHalfWidth(Center, Bottom, Top);
            if (HalfGap <= 0)
            {
                continue;
            }
            const int32 Left = FMath::Max(-Width, Center.X - HalfGap);
            const int32 Right = FMath::Min(Width, Center.X + HalfGap);
            if (Left < Right)
            {
                Gaps.Emplace(Left, Right);
            }
        }
        Gaps.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X < B.X; });

        TArray<int32> CurrentBand;
        const auto AddSpan = [&](int32 Left, int32 Right)
        {
            if (Left >= Right)
            {
                return;
            }
            for (int32 Index : PreviousBand)
            {
                FWallSpan& Previous = Spans[Index];
                if (Previous.Left == Left && Previous.Right == Right)
                {
                    Previous.Top = Top;
                    CurrentBand.Add(Index);
                    return;
                }
            }
            CurrentBand.Add(Spans.Add({Left, Right, Bottom, Top}));
        };

        int32 Start = -Width;
        for (const FIntPoint Gap : Gaps)
        {
            AddSpan(Start, Gap.X);
            Start = FMath::Max(Start, Gap.Y);
        }
        AddSpan(Start, Width);
        PreviousBand = MoveTemp(CurrentBand);
    }
    return Spans;
}
}

AMarau6DestructibleSection::AMarau6DestructibleSection()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    PrimaryActorTick.bCanEverTick = false;
    SetReplicateMovement(true);

    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("WallRoot")));
    IntactCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("IntactCollision"));
    IntactCollision->SetupAttachment(GetRootComponent());
    IntactCollision->SetBoxExtent(FVector(HalfDepth, HalfWidth, HalfHeight));
    IntactCollision->SetCollisionProfileName(TEXT("BlockAll"));
    IntactCollision->SetGenerateOverlapEvents(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterial> Material(TEXT("/Game/Marau6/Effects/M_ShotGlow.M_ShotGlow"));
    const auto MakeVisual = [&](const TCHAR* Name)
    {
        auto* Mesh = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
        Mesh->SetupAttachment(GetRootComponent());
        Mesh->SetStaticMesh(Cube.Object);
        Mesh->SetMaterial(0, Material.Object);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        return Mesh;
    };
    Surface = MakeVisual(TEXT("WallSurface"));
    Marks = MakeVisual(TEXT("ImpactMarks"));
}

void AMarau6DestructibleSection::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode() != NM_DedicatedServer)
    {
        if (auto* Material = Surface->CreateDynamicMaterialInstance(0))
        {
            Material->SetVectorParameterValue(TEXT("GlowColor"), FLinearColor(.035f, .23f, .90f));
        }
        if (auto* Material = Marks->CreateDynamicMaterialInstance(0))
        {
            Material->SetVectorParameterValue(TEXT("GlowColor"), FLinearColor(.006f, .013f, .038f));
        }
    }
    OnRep_WallState();
}

void AMarau6DestructibleSection::SetBarrierIndex(int32 Index)
{
    if (HasAuthority())
    {
        BarrierIndex = Index;
        ForceNetUpdate();
    }
}

float AMarau6DestructibleSection::TakeDamage(float Damage, const FDamageEvent& Event, AController* EventInstigator, AActor* Causer)
{
    if (!HasAuthority() || !CanBeDamaged() || !FMath::IsFinite(Damage) || Damage <= 0.f ||
        !GetWorld() || GetWorld()->bIsTearingDown)
    {
        return 0.f;
    }

    FVector Local = FVector::ZeroVector;
    if (Event.IsOfType(FPointDamageEvent::ClassID))
    {
        Local = GetActorTransform().InverseTransformPosition(static_cast<const FPointDamageEvent&>(Event).HitInfo.ImpactPoint);
    }
    if (Local.ContainsNaN() || FMath::Abs(Local.Y) > HalfWidth + 1 || FMath::Abs(Local.Z) > HalfHeight + 1)
    {
        return 0.f;
    }
    const FIntPoint Center(FMath::Clamp(FMath::RoundToInt(Local.Y), -HalfWidth, HalfWidth),
        FMath::Clamp(FMath::RoundToInt(Local.Z), -HalfHeight, HalfHeight));

    FMarau6WallImpact* Spot = nullptr;
    int32 Nearest = ClusterRadius * ClusterRadius + 1;
    for (auto& Impact : WallState.Impacts)
    {
        if (Impact.Damage >= WallResistance)
        {
            const int32 Bottom = FMath::Min(HalfHeight - WallBandHeight,
                -HalfHeight + ((Center.Y + HalfHeight) / WallBandHeight) * WallBandHeight);
            const int32 HalfGap = Marau6OpeningHalfWidth(Impact.Center, Bottom, Bottom + WallBandHeight);
            if (FMath::Abs(Center.X - Impact.Center.X) < HalfGap)
            {
                return 0.f;
            }
            continue;
        }
        const FIntPoint Delta = Center - Impact.Center;
        const int32 Distance = Delta.X * Delta.X + Delta.Y * Delta.Y;
        if (Distance < Nearest)
        {
            Nearest = Distance;
            Spot = &Impact;
        }
    }
    if (!Spot)
    {
        if (WallState.Impacts.Num() >= MaxWallImpacts)
        {
            return 0.f;
        }
        Spot = &WallState.Impacts.AddDefaulted_GetRef();
        Spot->Center = Center;
    }

    const float Applied = FMath::Min(Damage, WallResistance - Spot->Damage);
    if (Applied <= 0.f)
    {
        return 0.f;
    }
    Spot->Damage += Applied;
    const bool bOpened = Spot->Damage >= WallResistance;
    const FIntPoint OpeningCenter = Spot->Center;
    OnRep_WallState();
    ForceNetUpdate();
    if (bOpened)
    {
        MulticastBreak(OpeningCenter, WallState.Generation);
    }
    Super::TakeDamage(Applied, Event, EventInstigator, Causer);
    return Applied;
}

void AMarau6DestructibleSection::ResetWall()
{
    if (HasAuthority())
    {
        ++WallState.Generation;
        WallState.Impacts.Reset();
        OnRep_WallState();
        ForceNetUpdate();
    }
}

void AMarau6DestructibleSection::RebuildWall(const TArray<FIntPoint>& Openings)
{
    const bool bVisual = GetNetMode() != NM_DedicatedServer;
    if (bVisual)
    {
        Surface->ClearInstances();
    }
    for (UBoxComponent* Box : WallCollision)
    {
        Box->DestroyComponent();
    }
    WallCollision.Reset();

    IntactCollision->SetCollisionEnabled(Openings.IsEmpty() ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
    for (const FWallSpan& Span : Marau6SolidSpans(Openings))
    {
        const FVector Center(0, (Span.Left + Span.Right) * .5, (Span.Bottom + Span.Top) * .5);
        const FVector Extent(HalfDepth, (Span.Right - Span.Left) * .5, (Span.Top - Span.Bottom) * .5);
        if (bVisual)
        {
            Surface->AddInstance(FTransform(FQuat::Identity, Center, Extent * (2.0 / CubeSize)));
        }
        if (!Openings.IsEmpty())
        {
            auto* Box = NewObject<UBoxComponent>(this);
            Box->SetupAttachment(GetRootComponent());
            Box->SetRelativeLocation(Center);
            Box->SetBoxExtent(Extent);
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetGenerateOverlapEvents(false);
            Box->SetCanEverAffectNavigation(GetNetMode() != NM_Client);
            Box->RegisterComponent();
            WallCollision.Add(Box);
        }
    }
    AppliedOpenings = Openings;
    bGeometryBuilt = true;
}

void AMarau6DestructibleSection::OnRep_WallState()
{
    if (!HasActorBegunPlay())
    {
        return;
    }

    TArray<FIntPoint> Openings;
    for (const auto& Impact : WallState.Impacts)
    {
        if (Impact.Damage >= WallResistance)
        {
            Openings.Add(Impact.Center);
        }
    }
    if (!bGeometryBuilt || Openings != AppliedOpenings)
    {
        RebuildWall(Openings);
    }
    if (GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    Marks->ClearInstances();
    for (const auto& Impact : WallState.Impacts)
    {
        if (Impact.Damage >= WallResistance || Openings.ContainsByPredicate([&](FIntPoint Opening)
        {
            const FIntPoint Delta = Impact.Center - Opening;
            return Delta.X * Delta.X + Delta.Y * Delta.Y < OpeningRadius * OpeningRadius;
        }))
        {
            continue;
        }

        const double Size = FMath::Lerp(.075, .22, double(Impact.Damage / WallResistance));
        for (const int32 Side : {-1, 1})
        {
            const FVector Center(Side * (HalfDepth + .28), Impact.Center.X, Impact.Center.Y);
            Marks->AddInstance(FTransform(FRotator(0, 0, 31), Center, FVector(.004, .028, Size)));
            if (Impact.Damage >= 50.f)
            {
                Marks->AddInstance(FTransform(FRotator(0, 0, -49), Center, FVector(.004, .019, Size * .82)));
            }
        }
    }
}

void AMarau6DestructibleSection::MulticastBreak_Implementation(FIntPoint Center, uint32 Generation)
{
    if (GetNetMode() == NM_DedicatedServer || Generation != WallState.Generation)
    {
        return;
    }
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector Point = GetActorTransform().TransformPosition(FVector(0, Center.X, Center.Y));
    GetWorld()->SpawnActor<AMarau6SectionDebris>(Point, GetActorRotation(), Spawn);
}

void AMarau6DestructibleSection::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMarau6DestructibleSection, WallState);
    DOREPLIFETIME(AMarau6DestructibleSection, BarrierIndex);
}

AMarau6SectionDebris::AMarau6SectionDebris()
{
    bReplicates=false;PrimaryActorTick.bCanEverTick=true;SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterial> Material(TEXT("/Game/Marau6/Effects/M_ShotGlow.M_ShotGlow"));
    for(int32 N=0;N<5;N++)
    {auto* M=CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Fragment%d"),N));M->SetupAttachment(GetRootComponent());M->SetStaticMesh(Cube.Object);M->SetMaterial(0,Material.Object);M->SetRelativeScale3D(FVector(.045,.075,.09));M->SetCollisionEnabled(ECollisionEnabled::NoCollision);M->SetCanEverAffectNavigation(false);Pieces.Add(M);}
}
void AMarau6SectionDebris::BeginPlay()
{Super::BeginPlay();SetLifeSpan(.65f);for(auto P:Pieces)if(auto* M=P->CreateDynamicMaterialInstance(0))M->SetVectorParameterValue(TEXT("GlowColor"),FLinearColor(.03,.16,.6));}
void AMarau6SectionDebris::Tick(float Delta)
{
    Super::Tick(Delta);Age+=Delta;
    for(int32 N=0;N<Pieces.Num();N++)
    {Pieces[N]->SetRelativeLocation(FVector((N%2?1:-1)*Age*80,(N-2)*Age*100,(N%3)*25+Age*90-350*Age*Age));Pieces[N]->SetRelativeRotation(FRotator(Age*180,N*38,Age*230));}
}
