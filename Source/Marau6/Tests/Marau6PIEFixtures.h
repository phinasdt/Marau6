#pragma once

#include "Marau6Character.h"
#include "Marau6HUDWidget.h"
#include "Marau6InventoryWidget.h"
#include "Marau6LootActor.h"
#include "Marau6PlayerController.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"

namespace Marau6PIE
{
template<typename T>
T* FirstActor(UWorld& World)
{
    TActorIterator<T> Actors(&World);
    return Actors ? *Actors : nullptr;
}

inline const FMarau6Item* ItemWithId(const TArray<FMarau6Item>& Items, FGuid Id)
{
    return Items.FindByPredicate([Id](const FMarau6Item& Item) { return Item.Id == Id; });
}

inline AMarau6LootActor* LootWithId(UWorld& World, FGuid Id)
{
    for (TActorIterator<AMarau6LootActor> It(&World); It; ++It)
        if (It->GetItem().Id == Id) return *It;
    return nullptr;
}

inline void Capture(AMarau6PlayerController& PC, const TCHAR* Name, const TCHAR* Flag = TEXT("Marau6ProgressionRender"))
{
    if (!FParse::Param(FCommandLine::Get(), Flag)) return;
    TArray<FColor> Pixels;
    FIntVector Size = FIntVector::ZeroValue;
    bool bCaptured = false;
    if (PC.IsInventoryAtBase() && PC.GetInventoryWidget())
    {
        bCaptured = FSlateApplication::Get().TakeScreenshot(PC.GetInventoryWidget()->TakeWidget(), Pixels, Size);
    }
    else if (PC.GetHUDWidget())
    {
        auto Window = FSlateApplication::Get().FindWidgetWindow(PC.GetHUDWidget()->TakeWidget());
        if (Window.IsValid()) bCaptured = FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(), Pixels, Size);
    }
    if (!bCaptured)
    {
        ULocalPlayer* Player = PC.GetLocalPlayer();
        auto* Viewport = Player && Player->ViewportClient ? Player->ViewportClient->Viewport : nullptr;
        if (!Viewport || !Viewport->ReadPixels(Pixels)) return;
        const FIntPoint ViewSize = Viewport->GetSizeXY();
        Size = FIntVector(ViewSize.X, ViewSize.Y, 1);
    }
    TArray<uint8> PNG;
    FImageUtils::CompressImageArray(Size.X, Size.Y, Pixels, PNG);
    FFileHelper::SaveArrayToFile(PNG, *(FPaths::ProjectDir() / TEXT("LocalSettings") / Name));
}

struct FTestPlayer
{
    AMarau6PlayerController* Local = nullptr;
    AMarau6PlayerController* Remote = nullptr;
    AMarau6Character* Client() const { return Local ? Cast<AMarau6Character>(Local->GetPawn()) : nullptr; }
    AMarau6Character* Server() const { return Remote ? Cast<AMarau6Character>(Remote->GetPawn()) : nullptr; }

    void AimAt(FVector Point) const
    {
        Remote->SetControlRotation((Point - Server()->GetPawnViewLocation()).Rotation());
        Local->SetControlRotation((Point - Client()->GetPawnViewLocation()).Rotation());
    }

    // Position the tests at the authored points; only the owning clients perform gameplay actions.
    void Position(FVector Spot, FVector Look) const
    {
        AMarau6Character* Pawn = Server();
        Pawn->SetActorLocation(Spot, false, nullptr, ETeleportType::TeleportPhysics);
        Pawn->GetCharacterMovement()->StopMovementImmediately();
        Remote->ClientSetLocation(Spot, (Look - Pawn->GetPawnViewLocation()).Rotation());
        Pawn->ForceNetUpdate();
        AimAt(Look);
    }

    void Fire() const
    {
        Client()->ProcessEvent(Client()->FindFunction(TEXT("ServerFire")), nullptr);
    }
};

}
