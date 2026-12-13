#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Marau6DestructibleSection.generated.h"

class UBoxComponent;
class UInstancedStaticMeshComponent;

USTRUCT()
struct FMarau6WallImpact
{
    GENERATED_BODY()

    // Coordinates in centimetres in the wall's local Y/Z plane.
    UPROPERTY() FIntPoint Center = FIntPoint::ZeroValue;
    UPROPERTY() float Damage = 0.f;
};

USTRUCT()
struct FMarau6WallState
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() TArray<FMarau6WallImpact> Impacts;
};

/** One continuous wall. Each impact cluster can open a small hole through it. */
UCLASS()
class AMarau6DestructibleSection : public AActor
{
    GENERATED_BODY()

public:
    AMarau6DestructibleSection();

    static constexpr int32 HalfWidth = 180;
    static constexpr int32 HalfHeight = 120;
    static constexpr int32 HalfDepth = 10;

    int32 GetBarrierIndex() const { return BarrierIndex; }
    void SetBarrierIndex(int32 Index);
    void ResetWall();
    virtual float TakeDamage(float Damage, const FDamageEvent& Event, AController* Instigator, AActor* Causer) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Props) const override;

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY(ReplicatedUsing=OnRep_WallState) FMarau6WallState WallState;
    UPROPERTY(Replicated) int32 BarrierIndex = -1;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> IntactCollision;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Surface;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Marks;
    UPROPERTY() TArray<TObjectPtr<UBoxComponent>> WallCollision;
    TArray<FIntPoint> AppliedOpenings;
    bool bGeometryBuilt = false;

    void RebuildWall(const TArray<FIntPoint>& Openings);
    UFUNCTION() void OnRep_WallState();
    UFUNCTION(NetMulticast, Unreliable) void MulticastBreak(FIntPoint Center, uint32 Generation);
};

/** Visual shards are local and expire quickly. */
UCLASS(NotPlaceable, Transient)
class AMarau6SectionDebris : public AActor
{
    GENERATED_BODY()

public:
    AMarau6SectionDebris();
    virtual void Tick(float Delta) override;

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY() TArray<TObjectPtr<class UStaticMeshComponent>> Pieces;
    float Age = 0.f;
};
