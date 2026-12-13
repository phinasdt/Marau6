#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Marau6ExtractionZone.generated.h"
class AMarau6Character;
class UBoxComponent;
class UStaticMeshComponent;
class UMaterialInterface;
class UTextRenderComponent;

/** Static extraction area. Presence is checked by the server, never a client RPC. */
UCLASS()
class AMarau6ExtractionZone : public AActor
{
    GENERATED_BODY()
public:
    AMarau6ExtractionZone();
    bool ContainsCharacter(const AMarau6Character* Character) const;
    float GetHoldSeconds() const;
    bool IsOpen() const { return !bRequiresPanel || bPanelActivated; }
    bool IsTerminalExit() const { return bTerminalExit; }
    bool RequiresPanel() const { return bRequiresPanel; }
    FVector GetPanelLocation() const;
    FString GetRouteStatus() const;
    void ResetForRound();
    static AMarau6ExtractionZone* LookedAtPanel(const AMarau6Character& Character);
    void ActivatePanel(const AMarau6Character& Character);
    FName GetSiteName() const { return SiteName; }
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void SetSiteName(FName Name);
private:
    UFUNCTION() void RefreshSignals();
    UPROPERTY(ReplicatedUsing=RefreshSignals) bool bPanelActivated = false;
    bool bTerminalExit = false;
    bool bRequiresPanel = false;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> PanelBounds;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PanelMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PanelStand;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> PanelLabel;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Bounds;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FloorMarker;
    UPROPERTY() TObjectPtr<UMaterialInterface> OpenFloor;
    UPROPERTY() TObjectPtr<UMaterialInterface> LockedFloor;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> Label;
    UPROPERTY(EditInstanceOnly, Category="Extraction")
    FName SiteName;
    UPROPERTY(EditAnywhere, Category="Extraction", meta=(ClampMin="1.0", ClampMax="60.0"))
    float HoldSeconds = 5.f;
};
