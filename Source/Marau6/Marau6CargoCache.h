#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Marau6CargoCache.generated.h"

class AMarau6Character;
class UBoxComponent;
class UStaticMeshComponent;
class UTextRenderComponent;

USTRUCT()
struct FMarau6CargoState
{
    GENERATED_BODY()

    UPROPERTY() TObjectPtr<AMarau6Character> Opener;
    UPROPERTY() double FinishesAt = 0.0;
    UPROPERTY() bool bOpened = false;
};

/** The single timed objective in the Terminal. Opening and reward ownership are server decisions. */
UCLASS()
class AMarau6CargoCache : public AActor
{
    GENERATED_BODY()

public:
    AMarau6CargoCache();
    static AMarau6CargoCache* LookedAt(const AMarau6Character& Player);
    bool BeginOpening(AMarau6Character& Player);
    void ResetForRound(FGuid Round, int32 Layout);
    int32 GetLayout() const { return LayoutIndex; }
    FString Prompt(const AMarau6Character& Player) const;
    bool IsOpened() const { return State.bOpened; }
    const AMarau6Character* GetOpener() const { return State.Opener.Get(); }
    static constexpr double OpeningSeconds = 4.0;

    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
    bool Eligible(const AMarau6Character& Player) const;
    UFUNCTION() void OnRep_State();

    UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Bounds;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Container;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Lid;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> Label;
    UPROPERTY(ReplicatedUsing=OnRep_State) FMarau6CargoState State;
    UPROPERTY(Replicated) int32 LayoutIndex = INDEX_NONE;
    FGuid Reward;
    float HealthAtStart = 0.f;
};
