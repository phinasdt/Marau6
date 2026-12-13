#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <limits>
#include "Engine/World.h"
#include "Marau6DestructibleSection.h"
#include "Marau6Destruction.h"
#include "Marau6Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavMesh/RecastNavMesh.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/DamageEvents.h"
#include "UObject/UnrealType.h"

namespace
{
bool Marau6TestWallTrace(UWorld& World, const FVector& Center)
{
    FHitResult Hit;
    return World.LineTraceSingleByChannel(Hit, Center - FVector(80, 0, 0), Center + FVector(80, 0, 0), ECC_Visibility);
}

float Marau6TestWallImpact(AMarau6DestructibleSection& Wall, FVector2D Local, float Damage=25.f, bool bReverse=false)
{
    FPointDamageEvent Event;
    Event.HitInfo.ImpactPoint = Wall.GetActorTransform().TransformPosition(FVector(bReverse ? 10 : -10, Local.X, Local.Y));
    return Wall.TakeDamage(Damage, Event, nullptr, nullptr);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6SectionDamageTest,"Marau6.Destruction.LocalImpact",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMarau6SectionDamageTest::RunTest(const FString&)
{
    const FProperty* State=FindFProperty<FProperty>(AMarau6DestructibleSection::StaticClass(),TEXT("WallState"));
    TestTrue(TEXT("Wall state replicates"),State && State->HasAnyPropertyFlags(CPF_Net));

    auto* World=UWorld::CreateWorld(EWorldType::Game,false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    World->InitializeActorsForPlay(FURL());
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); if(World->IsRooted())World->RemoveFromRoot(); };
    auto* Wall=World->SpawnActor<AMarau6DestructibleSection>(FVector(0,0,120),FRotator::ZeroRotator);
    if(!Wall->HasActorBegunPlay())Wall->DispatchBeginPlay();

    const FVector2D A(47,20), B(-65,-10);
    const FVector WorldA(0,A.X,120+A.Y), WorldB(0,B.X,120+B.Y);
    for(int32 Count=0;Count<3;++Count)
    {
        TestEqual(TEXT("One rifle hit adds a quarter of the local damage"),Marau6TestWallImpact(*Wall,A+FVector2D(Count*3,0)),25.f);
        TestEqual(TEXT("Separate shot applies independently"),Marau6TestWallImpact(*Wall,B),25.f);
        TestTrue(TEXT("Partial damage keeps the wall solid"),Marau6TestWallTrace(*World,WorldA));
    }
    TestEqual(TEXT("Fourth nearby hit also works from the reverse face"),Marau6TestWallImpact(*Wall,A+FVector2D(5,-5),25,true),25.f);
    TestFalse(TEXT("Opening at the impact, away from the wall centre"),Marau6TestWallTrace(*World,WorldA));
    TestTrue(TEXT("Other cluster is still closed"),Marau6TestWallTrace(*World,WorldB));
    TestTrue(TEXT("Nearby untouched wall is solid"),Marau6TestWallTrace(*World,WorldA+FVector(0,44,0)));
    TestTrue(TEXT("Round outline leaves corner intact"),Marau6TestWallTrace(*World,WorldA+FVector(0,27,24)));
    FHitResult Hit;
    TestTrue(TEXT("Small hole still blocks a player capsule"),World->SweepSingleByChannel(
        Hit,WorldA-FVector(80,0,0),WorldA+FVector(80,0,0),FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(34,90)));

    TestEqual(TEXT("Negative damage refused"),Marau6TestWallImpact(*Wall,B,-1),0.f);
    TestEqual(TEXT("Infinite damage refused"),Marau6TestWallImpact(*Wall,B,std::numeric_limits<float>::infinity()),0.f);
    TestEqual(TEXT("A fourth hit opens the second cluster"),Marau6TestWallImpact(*Wall,B),25.f);
    TestFalse(TEXT("Both holes remain open"),Marau6TestWallTrace(*World,WorldA) || Marau6TestWallTrace(*World,WorldB));

    const FVector2D Edge(-173,91);
    TestEqual(TEXT("Any positive server damage can open a hole at the edge"),Marau6TestWallImpact(*Wall,Edge,500),100.f);
    TestFalse(TEXT("Edge hole is open"),Marau6TestWallTrace(*World,FVector(0,Edge.X,120+Edge.Y)));
    TestTrue(TEXT("Solid web between holes remains"),Marau6TestWallTrace(*World,FVector(0,0,100)));

    const FVector2D Between(8,20);
    TestEqual(TEXT("A new impact outside the existing hole can enlarge it"),Marau6TestWallImpact(*Wall,Between,100),100.f);
    TestFalse(TEXT("Overlapping openings merge at their intersection"),Marau6TestWallTrace(*World,WorldA-FVector(0,19,0)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6SectionLifecycleTest,"Marau6.Destruction.Lifecycle",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMarau6SectionLifecycleTest::RunTest(const FString&)
{
    TestEqual(TEXT("Navigation supports dynamic collision"),GetDefault<ARecastNavMesh>()->GetRuntimeGenerationMode(),ERuntimeGenerationType::Dynamic);
    auto* World=UWorld::CreateWorld(EWorldType::Game,false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    World->InitializeActorsForPlay(FURL());
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); if(World->IsRooted())World->RemoveFromRoot(); };
    const FVector Center(0,0,120);
    auto* Wall=World->SpawnActor<AMarau6DestructibleSection>(Center,FRotator::ZeroRotator);
    if(!Wall->HasActorBegunPlay())Wall->DispatchBeginPlay();
    auto* Manager=World->GetSubsystem<UMarau6Destruction>();
    Manager->ResetForRound(TEXT("first"));

    for(int32 Hit=0;Hit<3;++Hit)Wall->TakeDamage(25.f,FDamageEvent(),nullptr,nullptr);
    Manager->ResetForRound(TEXT("first"));
    TestTrue(TEXT("Wall still blocks before the fourth hit"),Marau6TestWallTrace(*World,Center));
    Wall->TakeDamage(25.f,FDamageEvent(),nullptr,nullptr);
    TestFalse(TEXT("Restarting same round did not reset partial damage"),Marau6TestWallTrace(*World,Center));

    Wall->SetRole(ROLE_SimulatedProxy);
    Manager->ResetForRound(TEXT("unauthorised"));
    TestFalse(TEXT("Client cannot repair wall"),Marau6TestWallTrace(*World,Center));
    TestEqual(TEXT("Client cannot damage wall"),Marau6TestWallImpact(*Wall,FVector2D(70,0),100),0.f);
    Wall->SetRole(ROLE_Authority);
    Manager->ResetForRound(TEXT("second"));
    TestFalse(TEXT("Round reset still waits for navigation"),Manager->IsReadyForRound());
    TestTrue(TEXT("New round closes old hole"),Marau6TestWallTrace(*World,Center));
    Wall->TakeDamage(25.f,FDamageEvent(),nullptr,nullptr);
    TestTrue(TEXT("New round clears accumulated damage"),Marau6TestWallTrace(*World,Center));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6SectionFireTest,"Marau6.Destruction.ServerFire",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMarau6SectionFireTest::RunTest(const FString&)
{
    auto* World=UWorld::CreateWorld(EWorldType::Game,false);
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    World->InitializeActorsForPlay(FURL());
    ON_SCOPE_EXIT { GEngine->DestroyWorldContext(World); World->DestroyWorld(false); if(World->IsRooted())World->RemoveFromRoot(); };
    auto* Class=LoadClass<AMarau6Character>(nullptr,TEXT("/Game/FirstPerson/Blueprints/BP_FirstPersonCharacter.BP_FirstPersonCharacter_C"));
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Shooter=World->SpawnActor<AMarau6Character>(Class,FVector(-400,48,96),FRotator::ZeroRotator,Spawn);
    auto* Controller=World->SpawnActor<APlayerController>();
    Controller->Possess(Shooter);
    Controller->SetControlRotation(FRotator::ZeroRotator);
    Shooter->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
    auto* Target=World->SpawnActor<AMarau6Character>(Class,FVector(400,48,96),FRotator::ZeroRotator,Spawn);
    auto* Wall=World->SpawnActor<AMarau6DestructibleSection>(FVector(0,0,120),FRotator::ZeroRotator);
    if(!Wall->HasActorBegunPlay())Wall->DispatchBeginPlay();

    for(int32 Shot=0;Shot<4;++Shot)
    {
        Shooter->ProcessEvent(Shooter->FindFunction(TEXT("ServerFire")),nullptr);
        ++GFrameCounter;
        World->Tick(LEVELTICK_TimeOnly,.3f);
    }
    TestEqual(TEXT("The breaking shot stops at the wall"),Target->GetHealth(),100.f);
    TestEqual(TEXT("Four shots cost four rounds"),Shooter->GetMagazineAmmo(),16);
    TestEqual(TEXT("Four shots cost four percent wear"),Shooter->GetRifleDurability(),9600);
    Shooter->ProcessEvent(Shooter->FindFunction(TEXT("ServerFire")),nullptr);
    TestEqual(TEXT("The next shot crosses the new opening"),Target->GetHealth(),75.f);
    const FVector Eye=Shooter->GetPawnViewLocation();
    TestTrue(TEXT("Wall is still solid off the aim point"),Marau6TestWallTrace(*World,FVector(0,-48,Eye.Z)));
    return true;
}
#endif
