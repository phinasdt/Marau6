#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "UObject/StrongObjectPtr.h"
#include "Marau6DestructibleSection.h"
#include "Marau6Destruction.h"
#include "Marau6Character.h"
#include "Marau6PlayerController.h"
#include "Marau6Persistence.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/DamageEvents.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Editor.h"

namespace
{
AMarau6DestructibleSection* FirstMarau6TestWall(UWorld* World)
{
    for(TActorIterator<AMarau6DestructibleSection> It(World);It;++It)
    {
        if(It->GetBarrierIndex()==0)return *It;
    }
    return nullptr;
}

bool Marau6PIEWallBlocks(UWorld* World, const FVector& Point)
{
    auto* Wall=FirstMarau6TestWall(World);
    FHitResult Hit;
    return Wall && World->LineTraceSingleByChannel(Hit,Point-FVector(85,0,0),Point+FVector(85,0,0),ECC_Visibility) && Hit.GetActor()==Wall;
}

class FMarau6WallPIEFlow : public IAutomationLatentCommand
{
    FAutomationTestBase* Test;
    TStrongObjectPtr<ULevelEditorPlaySettings> Settings;
    int32 Phase=0;
    int32 Shots=0;
    double Started=FPlatformTime::Seconds();
    double NextAction=0;
    double NextServerShot=0;
    double LastShotSentAt=0;
    FVector AimPoint;
    FNavLocation NavLeft,NavRight;
    FString OriginalRound;
    bool bRender=FParse::Param(FCommandLine::Get(),TEXT("Marau6DestructionRender"));

    void AdvanceAt(double Now, double Delay=0)
    {
        UE_LOG(LogTemp,Display,TEXT("MARAU6_DESTRUCTION phase=%d passed"),Phase);
        ++Phase;
        NextAction=Now+Delay;
    }

    void Capture(AMarau6PlayerController* PC,const TCHAR* File)
    {
        if(!bRender || !PC->GetLocalPlayer())return;
        auto* Viewport=PC->GetLocalPlayer()->ViewportClient->Viewport;
        if(!Viewport)return;
        TArray<FColor> Pixels;
        TArray<uint8> PNG;
        if(Viewport->ReadPixels(Pixels))
        {
            const FIntPoint Size=Viewport->GetSizeXY();
            FImageUtils::CompressImageArray(Size.X,Size.Y,Pixels,PNG);
            FFileHelper::SaveArrayToFile(PNG,*(FPaths::ProjectDir()/TEXT("LocalSettings")/File));
        }
    }

    bool HasDetour(UWorld* World) const
    {
        const auto* Path=UNavigationSystemV1::FindPathToLocationSynchronously(World,NavLeft.Location,NavRight.Location);
        return Path && Path->IsValid() && !Path->IsPartial() &&
            Path->GetPathLength()>FVector::Dist2D(NavLeft.Location,NavRight.Location)+40;
    }

public:
    FMarau6WallPIEFlow(FAutomationTestBase* In,ULevelEditorPlaySettings* InSettings):Test(In),Settings(InSettings){}

    bool Update() override
    {
        const double Now=FPlatformTime::Seconds();
        if(Now-Started>150)
        {
            Test->AddError(FString::Printf(TEXT("Destruction timed out during phase %d after %d shots"),Phase,Shots));
            return true;
        }
        if(Now<NextAction)return false;

        UWorld* Server=nullptr;
        TArray<UWorld*> Clients;
        for(const auto& Context:GEngine->GetWorldContexts())
        {
            if(auto* World=Context.World();World && World->WorldType==EWorldType::PIE)
            {
                if(World->GetNetMode()==NM_DedicatedServer)Server=World;
                else if(World->GetNetMode()==NM_Client)Clients.Add(World);
            }
        }
        if(!Server || Clients.Num()<2)return false;

        auto* Bridge=Server->GetSubsystem<UMarau6Persistence>();
        auto* Wall=FirstMarau6TestWall(Server);
        AMarau6PlayerController* Local[2]={
            Clients[0]->GetFirstPlayerController<AMarau6PlayerController>(),
            Clients[1]->GetFirstPlayerController<AMarau6PlayerController>()
        };
        if(!Bridge || !Wall || !Local[0] || !Local[1])return false;
        if(Phase==0)
        {
            if(!Bridge->CanMutate())return false;
            Test->TestEqual(TEXT("Arena contains three continuous walls"),Server->GetSubsystem<UMarau6Destruction>()->GetWallCount(),3);
            Local[0]->ServerSelectProfile(1);
            Local[1]->ServerSelectProfile(2);
            AdvanceAt(Now);
            return false;
        }

        AMarau6PlayerController* Remote[2]={};
        for(TActorIterator<AMarau6PlayerController> It(Server);It;++It)
        {
            const int32 Profile=It->GetBaseProfile();
            if(Profile==1 || Profile==2)Remote[Profile-1]=*It;
        }
        if(!Remote[0] || !Remote[1])return false;
        auto* A=Cast<AMarau6Character>(Remote[0]->GetPawn());
        auto* B=Cast<AMarau6Character>(Remote[1]->GetPawn());
        auto* ClientA=Cast<AMarau6Character>(Local[0]->GetPawn());
        if(!A || !B || !ClientA)return false;

        if(Phase==1)
        {
            if(Local[0]->GetBaseJson().IsEmpty() || Local[1]->GetBaseJson().IsEmpty())return false;
            if(!A->CanParticipate() || !B->CanParticipate())
            {
                if(!Local[0]->IsInRaid())Local[0]->ServerEnterRaid();
                if(!Local[1]->IsInRaid())Local[1]->ServerEnterRaid();
                NextAction=Now+.5;
                return false;
            }
            auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(Server);
            if(!Nav || Nav->HasDirtyAreasQueued() || Nav->IsNavigationBuildInProgress())return false;
            OriginalRound=Bridge->GetRoundId();
            const FVector Center=Wall->GetActorLocation()+FVector(0,47,0);
            const FVector Left=Center+FVector(-220,0,-26),Right=Center+FVector(220,0,-26);
            if(!Nav->ProjectPointToNavigation(Left,NavLeft,FVector(50,50,150)) ||
                !Nav->ProjectPointToNavigation(Right,NavRight,FVector(50,50,150)))
            {
                Test->AddError(TEXT("Wall approaches are not navigable"));
                return true;
            }
            Test->TestTrue(TEXT("Solid wall forces a navigation detour"),HasDetour(Server));
            A->SetActorLocation(Left);
            B->SetActorLocation(Right);
            A->GetCharacterMovement()->StopMovementImmediately();
            B->GetCharacterMovement()->StopMovementImmediately();
            AimPoint=Center+FVector(0,0,-10);
            const FRotator Aim=(AimPoint-A->GetPawnViewLocation()).Rotation();
            Remote[0]->ClientSetLocation(Left,Aim);
            Remote[1]->ClientSetLocation(Right,FRotator(0,180,0));
            AdvanceAt(Now,1.2);
            return false;
        }

        const FVector SolidPoint=AimPoint+FVector(0,-82,0);
        const auto BlocksOnTwoClients=[&](FVector Point)
        {
            return Marau6PIEWallBlocks(Clients[0],Point) && Marau6PIEWallBlocks(Clients[1],Point);
        };
        if(Phase==2)
        {
            if(A->GetMagazineAmmo()!=20-Shots)
            {
                if(Now-LastShotSentAt<5.0)return false;
                Test->AddError(FString::Printf(TEXT("Shot %d not confirmed: magazine %d, expected %d, server ready %d"),
                    Shots,A->GetMagazineAmmo(),20-Shots,Bridge->CanMutate()));
                return true;
            }
            if(Server->GetTimeSeconds()<NextServerShot || !Bridge->CanMutate())return false;
            if(Shots==3)
            {
                Test->TestTrue(TEXT("Three shots leave impact blocked on both clients"),BlocksOnTwoClients(AimPoint));
                Capture(Local[0],TEXT("destruction-local-three-hits.png"));
            }
            if(Shots==4)
            {
                AdvanceAt(Now,.6);
                return false;
            }
            if(Shots==0)Capture(Local[0],TEXT("destruction-local-intact.png"));
            const FRotator Aim=(AimPoint-A->GetPawnViewLocation()).Rotation();
            Local[0]->SetControlRotation(Aim);
            Remote[0]->SetControlRotation(Aim);
            ClientA->ProcessEvent(ClientA->FindFunction(TEXT("ServerFire")),nullptr);
            ++Shots;
            LastShotSentAt=Now;
            NextServerShot=Server->GetTimeSeconds()+.25;
            NextAction=Now+.55;
            return false;
        }

        if(Phase==3)
        {
            if(!FirstMarau6TestWall(Clients[0]) || !FirstMarau6TestWall(Clients[1]) ||
                Marau6PIEWallBlocks(Clients[0],AimPoint) || Marau6PIEWallBlocks(Clients[1],AimPoint))return false;
            Test->TestFalse(TEXT("The impact opens on the server"),Marau6PIEWallBlocks(Server,AimPoint));
            Test->TestTrue(TEXT("Solid wall beside the hole remains on both clients"),BlocksOnTwoClients(SolidPoint));
            Test->TestEqual(TEXT("Fourth shot ended at the wall"),B->GetHealth(),100.f);
            Capture(Local[0],TEXT("destruction-local-opening.png"));
            ClientA->ProcessEvent(ClientA->FindFunction(TEXT("ServerFire")),nullptr);
            AdvanceAt(Now,1.0);
            return false;
        }

        if(Phase==4)
        {
            auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(Server);
            if(Nav->HasDirtyAreasQueued() || Nav->IsNavigationBuildInProgress())return false;
            Test->TestEqual(TEXT("Fifth shot hits the player through the hole"),B->GetHealth(),75.f);
            Test->TestTrue(TEXT("Small hole does not become a path for bots"),HasDetour(Server));
            GEditor->RequestLateJoin();
            AdvanceAt(Now);
            return false;
        }

        if(Phase==5)
        {
            if(Clients.Num()<3 || !FirstMarau6TestWall(Clients.Last()))return false;
            if(Marau6PIEWallBlocks(Clients.Last(),AimPoint))return false;
            Test->TestTrue(TEXT("Late client sees the intact area beside the hole"),Marau6PIEWallBlocks(Clients.Last(),SolidPoint));
            TActorIterator<AMarau6SectionDebris> Debris(Clients.Last());
            Test->TestFalse(TEXT("Late join receives no old break effect"),bool(Debris));
            A->TakeDamage(100,FDamageEvent(),nullptr,nullptr);
            B->TakeDamage(100,FDamageEvent(),nullptr,nullptr);
            AdvanceAt(Now);
            return false;
        }

        if(Phase==6)
        {
            if(Remote[0]->IsInRaid() || Remote[1]->IsInRaid() || !Bridge->IsSettled())return false;
            Local[0]->ServerNextRound();
            AdvanceAt(Now);
            return false;
        }

        if(Bridge->GetRoundId()==OriginalRound || !Bridge->CanMutate() || !BlocksOnTwoClients(AimPoint))return false;
        Test->TestTrue(TEXT("New round repairs the opening on the server"),Marau6PIEWallBlocks(Server,AimPoint));
        Test->TestTrue(TEXT("Ready new round restores navigation"),HasDetour(Server));
        return true;
    }
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6DestructionPIE,"EditorLifecycle.DestructionOnlineAndTeardown",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMarau6DestructionPIE::RunTest(const FString&)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("Marau6Integration")) || !FParse::Param(FCommandLine::Get(),TEXT("Marau6DestructionTest")))
    {
        AddError(TEXT("Requires isolated launcher -PIE -Destruction"));
        return false;
    }
    FAutomationEditorCommonUtils::LoadMap(TEXT("/Game/FirstPerson/Lvl_FirstPerson"));
    auto* Settings=DuplicateObject(GetMutableDefault<ULevelEditorPlaySettings>(),GetTransientPackage());
    Settings->SetPlayNetMode(PIE_Client);
    Settings->SetPlayNumberOfClients(2);
    Settings->SetRunUnderOneProcess(true);
    Settings->NewWindowWidth=1050;
    Settings->NewWindowHeight=850;
    FRequestPlaySessionParams Params;
    Params.EditorPlaySettings=Settings;
    Params.bAllowOnlineSubsystem=false;
    ADD_LATENT_AUTOMATION_COMMAND(FStartPIEForAutomationCommand(Params));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(4));
    ADD_LATENT_AUTOMATION_COMMAND(FMarau6WallPIEFlow(this,Settings));
    ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2));
    return true;
}
#endif
