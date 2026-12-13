#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Marau6Arena.h"
#include "Marau6DestructibleSection.h"
#include "Marau6ExtractionZone.h"
#include "Marau6LootActor.h"

#include "ActorFactories/ActorFactory.h"
#include "AssetToolsModule.h"
#include "Builders/CubeBuilder.h"
#include "Components/LightComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Editor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/PointLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TargetPoint.h"
#include "Engine/TextRenderActor.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "FileHelpers.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include "UObject/UnrealType.h"

namespace
{
constexpr TCHAR ArenaAssets[] = TEXT("/Game/Marau6/Arena");
constexpr FLinearColor SignWhite(.90f, .95f, 1.f);
constexpr FLinearColor HangarColor(.10f, .43f, .41f);
constexpr FLinearColor CargoColor(.64f, .31f, .08f);
constexpr FLinearColor TerminalColor(.16f, .29f, .53f);
constexpr FLinearColor ExitColor(.16f, .72f, .50f);

class FArenaBuilder
{
public:
    explicit FArenaBuilder(UWorld& InWorld) : World(InWorld) {}

    bool Build();
    TArray<UPackage*> MaterialPackages;

private:
    UWorld& World;
    UStaticMesh* Cube = nullptr;
    UMaterialInterface* Grid = nullptr;
    UMaterialInterface* Steel = nullptr;
    UMaterialInterface* Hangar = nullptr;
    UMaterialInterface* Cargo = nullptr;
    UMaterialInterface* Terminal = nullptr;
    UMaterialInterface* Exit = nullptr;

    template<typename T>
    T* Place(const TCHAR* Label, const FVector& At, const FRotator& Rotation = FRotator::ZeroRotator)
    {
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        T* Actor = World.SpawnActor<T>(At, Rotation, Spawn);
        check(Actor);
        Actor->SetActorLabel(Label);
        return Actor;
    }

    UMaterialInterface* Paint(const TCHAR* Name, FLinearColor Color);
    void Box(const TCHAR* Name, FVector At, FVector Size, UMaterialInterface* PaintMaterial, bool bSolid = true);
    void Sign(const TCHAR* Text, FVector At, float Yaw, float Size, FLinearColor Color = SignWhite);
    void Marker(const TCHAR* Name, FVector At, FName Role, float Yaw = 0);
    void Supply(const TCHAR* Name, FVector At, EMarau6ItemKind Kind);
    void Divider(double X, int32 WallId, UMaterialInterface* Trim);
    void Crate(const TCHAR* Name, FVector At, FVector Size, UMaterialInterface* PaintMaterial);
    void Extraction(const TCHAR* Label, FVector At, bool bProtected);
    void SkyMesh(const TCHAR* Name, const TCHAR* MeshPath, const TCHAR* MaterialPath, FVector At, double Scale);
    void Light(const TCHAR* Name, FVector At, FLinearColor Color);
};

UMaterialInterface* FArenaBuilder::Paint(const TCHAR* Name, FLinearColor Color)
{
    const FString ObjectPath = FString::Printf(TEXT("%s/%s.%s"), ArenaAssets, Name, Name);
    auto* Instance = LoadObject<UMaterialInstanceConstant>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn);
    if (!Instance)
    {
        auto& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
        Instance = Cast<UMaterialInstanceConstant>(Tools.CreateAsset(Name, ArenaAssets,
            UMaterialInstanceConstant::StaticClass(), NewObject<UMaterialInstanceConstantFactoryNew>()));
    }
    if (!Instance) return nullptr;
    Instance->SetParentEditorOnly(Grid);
    const auto Set = [Instance](const TCHAR* Parameter, FLinearColor Value)
    {
        Value.A = 1.f;
        Instance->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Parameter), Value);
    };
    Set(TEXT("SurfaceColor"), Color);
    Set(TEXT("TopSurfaceColor"), Color * .85f);
    Set(TEXT("GridColor"), Color * .40f);
    Set(TEXT("TopGridColor"), Color * .42f);
    Set(TEXT("SubGridColor"), Color * .78f);
    Set(TEXT("TopSubGridGridColor"), Color * .75f);
    Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Roughness")), .78f);
    Instance->PostEditChange();
    Instance->MarkPackageDirty();
    MaterialPackages.AddUnique(Instance->GetOutermost());
    return Instance;
}

void FArenaBuilder::Box(const TCHAR* Name, FVector At, FVector Size, UMaterialInterface* PaintMaterial, bool bSolid)
{
    auto* Actor = Place<AStaticMeshActor>(Name, At);
    auto* Mesh = Actor->GetStaticMeshComponent();
    Mesh->SetStaticMesh(Cube);
    Mesh->SetMaterial(0, PaintMaterial);
    Mesh->SetCollisionProfileName(bSolid ? TEXT("BlockAll") : TEXT("NoCollision"));
    Mesh->SetGenerateOverlapEvents(false);
    Mesh->SetCanEverAffectNavigation(bSolid);
    if (!bSolid) Mesh->SetCastShadow(false);
    Actor->SetActorScale3D(Size / 100.);
}

void FArenaBuilder::Sign(const TCHAR* Text, FVector At, float Yaw, float Size, FLinearColor Color)
{
    auto* Actor = Place<ATextRenderActor>(Text, At, FRotator(0, Yaw, 0));
    auto* Label = Actor->GetTextRender();
    Label->SetText(FText::FromString(Text));
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetVerticalAlignment(EVRTA_TextCenter);
    Label->SetTextRenderColor(Color.ToFColorSRGB());
    Label->SetWorldSize(Size);
    Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void FArenaBuilder::Marker(const TCHAR* Name, FVector At, FName Role, float Yaw)
{
    Place<ATargetPoint>(Name, At, FRotator(0, Yaw, 0))->Tags.Add(Role);
}

void FArenaBuilder::Supply(const TCHAR* Name, FVector At, EMarau6ItemKind Kind)
{
    auto* Loot = Place<AMarau6LootActor>(Name, At);
    auto* Seed = FindFProperty<FEnumProperty>(AMarau6LootActor::StaticClass(), TEXT("SeedKind"));
    check(Seed);
    Seed->GetUnderlyingProperty()->SetIntPropertyValue(Seed->ContainerPtrToValuePtr<void>(Loot), (int64)Kind);
}

void FArenaBuilder::Divider(double X, int32 WallId, UMaterialInterface* Trim)
{
    // Two 9 m passages around an intact central bulkhead on each boundary.
    for (const double Side : {-1., 1.})
    {
        Box(TEXT("Bulkhead outer"), FVector(X, Side * 3080, 190), FVector(80, 840, 380), Steel);
        Box(TEXT("Bulkhead inner"), FVector(X, Side * 969, 190), FVector(80, 1582, 380), Steel);
        Box(TEXT("Lane lintel"), FVector(X, Side * 2210, 376), FVector(85, 970, 48), Trim);
        for (const double Y : {1760., 2660.})
        {
            Box(TEXT("Bulkhead edge"), FVector(X, Side * Y, 177), FVector(115, 46, 354), Trim);
        }
        Box(TEXT("Lane strip"), FVector(X, Side * 2165, 1), FVector(800, 52, 2), Trim, false);
    }
    Box(TEXT("Breach frame lintel"), FVector(X, 0, 308), FVector(80, 405, 136), Steel);
    auto* Wall = Place<AMarau6DestructibleSection>(TEXT("Blue breach panel"), FVector(X, 0, 120));
    Wall->SetBarrierIndex(WallId);
    Sign(TEXT("PAINEL DE RUPTURA"), FVector(X - 44, 0, 315), 180, 25);
    Sign(TEXT("PAINEL DE RUPTURA"), FVector(X + 44, 0, 315), 0, 25);
}

void FArenaBuilder::Crate(const TCHAR* Name, FVector At, FVector Size, UMaterialInterface* PaintMaterial)
{
    At.Z = Size.Z * .5;
    Box(Name, At, Size, PaintMaterial);
    for (double Side : {-1., 1.})
    {
        Box(TEXT("Crate corner railing"), At + FVector(Side * (Size.X * .5 - 20), 0, 0),
            FVector(24, Size.Y + 9, Size.Z + 6), Steel, false);
    }
    Box(TEXT("Crate top seam"), At + FVector(0, 0, Size.Z * .5 + 2),
        FVector(Size.X * .75, 23, 4), Steel, false);
}

void FArenaBuilder::Extraction(const TCHAR* Label, FVector At, bool bProtected)
{
    auto* Zone = Place<AMarau6ExtractionZone>(Label, At, FRotator(0, bProtected ? -90 : 180, 0));
    Zone->SetSiteName(FName(Label));
    // Terminal exits have lettering on their structures instead of floating text.
    Zone->FindComponentByClass<UTextRenderComponent>()->SetVisibility(false);
    const double X = At.X;
    const double Y = At.Y;
    for (const double Side : {-1., 1.})
    {
        Box(TEXT("Exit floor marking"), FVector(X, Y + Side * 200, 1), FVector(420, 37, 2), Exit, false);
        Box(TEXT("Exit floor marking"), FVector(X + Side * 200, Y, 1), FVector(37, 420, 2), Exit, false);
    }
    if (bProtected)
    {
        Box(TEXT("Shelter west wall"), FVector(X - 380, Y, 170), FVector(74, 870, 340), Steel);
        Box(TEXT("Shelter east wall"), FVector(X + 355, Y, 170), FVector(74, 870, 340), Steel);
        Box(TEXT("Shelter north wall"), FVector(X, Y + 435, 170), FVector(790, 76, 340), Steel);
        Box(TEXT("Shelter canopy"), FVector(X + 5, Y, 363), FVector(885, 932, 46), Terminal);
        Box(TEXT("Shelter west entrance strip"), FVector(X - 380, Y - 420, 171), FVector(104, 56, 342), Exit);
        Box(TEXT("Shelter east entrance strip"), FVector(X + 355, Y - 420, 171), FVector(104, 56, 342), Exit);
        Sign(TEXT("B  |  ABRIGO"), FVector(X, Y - 474, 365), -90, 54, ExitColor);
        Box(TEXT("Shelter status plate"), FVector(X, Y + 392, 215), FVector(530, 14, 115), Terminal, false);
        Sign(TEXT("EXTRAÇÃO B | ABRIGO"), FVector(X, Y + 382, 219), -90, 41, ExitColor);
        Sign(TEXT("PERMANEÇA NA ÁREA"), FVector(X, Y + 382, 162), -90, 29);
        Light(TEXT("Shelter fill"), FVector(X, Y, 320), FLinearColor(.46f, .83f, .68f));
    }
    else
    {
        for (const double Side : {-1., 1.})
        {
            Box(TEXT("Pad sign post"), FVector(X + 380, Y + Side * 320, 173), FVector(66, 66, 346), Steel);
        }
        Box(TEXT("Pad sign beam"), FVector(X + 380, Y, 365), FVector(66, 710, 96), Cargo);
        Sign(TEXT("A  |  PÁTIO"), FVector(X + 344, Y, 384), 180, 47);
        Sign(TEXT("PERMANEÇA NA ÁREA"), FVector(X + 344, Y, 345), 180, 28);
    }
}

void FArenaBuilder::SkyMesh(const TCHAR* Name, const TCHAR* MeshPath, const TCHAR* MaterialPath, FVector At, double Scale)
{
    UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
    UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, MaterialPath);
    if (!Mesh || !Material) return;
    const FRotator Rotation = At.IsZero() ? FRotator::ZeroRotator : FRotationMatrix::MakeFromZ(-At).Rotator();
    auto* Actor = Place<AStaticMeshActor>(Name, At, Rotation);
    auto* Component = Actor->GetStaticMeshComponent();
    Component->SetStaticMesh(Mesh);
    Component->SetMaterial(0, Material);
    Component->SetCastShadow(false);
    Component->SetCollisionProfileName(TEXT("NoCollision"));
    Component->SetCanEverAffectNavigation(false);
    Component->BoundsScale = 2.f;
    Actor->SetActorScale3D(FVector(Scale));
}

void FArenaBuilder::Light(const TCHAR* Name, FVector At, FLinearColor Color)
{
    auto* Source = Place<APointLight>(Name, At)->PointLightComponent.Get();
    Source->SetMobility(EComponentMobility::Movable);
    Source->SetIntensity(8500.f);
    Source->SetLightColor(Color);
    Source->SetAttenuationRadius(1300.f);
    Source->SetCastShadows(false);
}

bool FArenaBuilder::Build()
{
    Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    Grid = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Game/LevelPrototyping/Materials/MI_PrototypeGrid_TopDark.MI_PrototypeGrid_TopDark"));
    if (!Cube || !Grid) return false;

    Steel = Paint(TEXT("MI_ArenaSteel"), FLinearColor(.15f, .18f, .22f));
    Hangar = Paint(TEXT("MI_ArenaHangar"), HangarColor);
    Cargo = Paint(TEXT("MI_ArenaCargo"), CargoColor);
    Terminal = Paint(TEXT("MI_ArenaTerminal"), TerminalColor);
    Exit = Paint(TEXT("MI_ArenaExit"), ExitColor);
    if (!Steel || !Hangar || !Cargo || !Terminal || !Exit) return false;

    Box(TEXT("Deck"), FVector(0, 0, -80), FVector(9700, 7100, 160), Grid);
    for (double Side : {-1., 1.})
    {
        Box(TEXT("Perimeter long"), FVector(0, Side * 3540, 190), FVector(9800, 82, 380), Steel);
        Box(TEXT("Perimeter short"), FVector(Side * 4840, 0, 190), FVector(82, 7100, 380), Steel);
        Box(TEXT("Perimeter rail"), FVector(0, Side * 3500, 393), FVector(9700, 83, 50), Steel);
        Box(TEXT("Perimeter rail"), FVector(Side * 4800, 0, 393), FVector(83, 7100, 50), Steel);
        Box(TEXT("Hangar guidance"), FVector(-3090, Side * 2300, 1), FVector(2820, 30, 2), Hangar, false);
        Box(TEXT("Triagem guidance"), FVector(0, Side * 2300, 1), FVector(3070, 30, 2), Cargo, false);
        Box(TEXT("Terminal guidance"), FVector(3040, Side * 2300, 1), FVector(2820, 30, 2), Terminal, false);
    }
    Divider(-1600, 0, Cargo);
    Divider(1600, 1, Terminal);

    Box(TEXT("Hangar view baffle"), FVector(-3100, 0, 149), FVector(190, 2110, 298), Steel);
    Box(TEXT("Hangar nameplate"), FVector(-3210, 0, 267), FVector(42, 1450, 78), Hangar, false);
    Sign(TEXT("HANGAR"), FVector(-3236, 0, 273), 180, 62);
    Sign(TEXT("TRIAGEM  >"), FVector(-3206, 655, 179), 180, 37);
    Sign(TEXT("<  TRIAGEM"), FVector(-3206, -655, 179), 180, 37);
    for (const double X : {-4500., -3700.})
    {
        Box(TEXT("Hangar roof beam"), FVector(X, 0, 427), FVector(122, 3000, 86), Hangar);
        for (const double Side : {-1., 1.})
        {
            Box(TEXT("Hangar gantry support"), FVector(X, Side * 1470, 215), FVector(130, 118, 430), Steel);
        }
    }
    Box(TEXT("Hangar canopy"), FVector(-4090, 0, 490), FVector(1030, 3060, 40), Steel);
    Box(TEXT("Hangar auxiliary lighting bar"), FVector(-4240, 0, 463), FVector(28, 2000, 12), Hangar, false);
    for (const double Y : {-550., 550.})
    {
        auto* Start = Place<APlayerStart>(TEXT("Hangar player entry"), FVector(-4260, Y, 104));
        Start->PlayerStartTag = TEXT("Hangar");
    }

    Crate(TEXT("Hangar cargo"), FVector(-3230, -3020, 0), FVector(770, 540, 228), Hangar);
    Crate(TEXT("Hangar cargo"), FVector(-4010, 2760, 0), FVector(570, 490, 168), Hangar);
    Crate(TEXT("Hangar supplies cover"), FVector(-2480, 1100, 0), FVector(510, 590, 142), Steel);
    Supply(TEXT("Hangar - medkit"), FVector(-3670, -1340, 24), EMarau6ItemKind::Supply);
    Supply(TEXT("Hangar - ammo"), FVector(-3660, 1270, 24), EMarau6ItemKind::Ammo);
    Supply(TEXT("Hangar - part"), FVector(-2670, 720, 24), EMarau6ItemKind::Scrap);

    for (const double Y : {-2210., 2210.})
    {
        Sign(TEXT("TRIAGEM"), FVector(-1660, Y, 383), 180, 44);
        Sign(TEXT("TERMINAL"), FVector(1537, Y, 383), 180, 44);
        Sign(TEXT("HANGAR"), FVector(-1540, Y, 383), 0, 42);
        Sign(TEXT("TRIAGEM"), FVector(1660, Y, 383), 0, 42);
    }

    Box(TEXT("Triagem gantry post"), FVector(-750, 1265, 230), FVector(118, 118, 460), Cargo);
    Box(TEXT("Triagem gantry post"), FVector(670, 1265, 230), FVector(118, 118, 460), Cargo);
    Box(TEXT("Triagem gantry beam"), FVector(-40, 1265, 453), FVector(1560, 110, 95), Cargo);
    Sign(TEXT("TRIAGEM DE CARGA"), FVector(-40, 1206, 450), -90, 52);
    auto* Third = Place<AMarau6DestructibleSection>(TEXT("Triagem blue cover"), FVector(-50, 1050, 120), FRotator(0, 90, 0));
    Third->SetBarrierIndex(2);
    Crate(TEXT("Triagem cargo"), FVector(-990, -1275, 0), FVector(580, 370, 176), Cargo);
    Crate(TEXT("Triagem cargo"), FVector(890, -950, 0), FVector(524, 470, 220), Cargo);
    Crate(TEXT("Triagem cargo"), FVector(1090, 1150, 0), FVector(420, 540, 138), Steel);
    Crate(TEXT("Triagem low freight"), FVector(-880, 2680, 0), FVector(520, 510, 112), Cargo);
    Crate(TEXT("Triagem stacked freight base"), FVector(520, 3030, 0), FVector(820, 660, 190), Steel);
    Box(TEXT("Triagem stacked freight"), FVector(535, 3050, 271), FVector(610, 540, 162), Cargo);
    Crate(TEXT("Triagem south pallets"), FVector(880, -2960, 0), FVector(650, 460, 102), Cargo);
    Supply(TEXT("Triagem - rifle"), FVector(-640, -730, 27), EMarau6ItemKind::Rifle);
    Supply(TEXT("Triagem - medkit"), FVector(540, -700, 25), EMarau6ItemKind::Supply);
    Supply(TEXT("Triagem - part"), FVector(-1150, 1560, 25), EMarau6ItemKind::Scrap);
    Supply(TEXT("Triagem - ammo"), FVector(720, 1690, 25), EMarau6ItemKind::Ammo);
    Supply(TEXT("Triagem - part"), FVector(-120, 2740, 25), EMarau6ItemKind::Scrap);
    Extraction(TEXT("A | PÁTIO"), FVector(-475, -2570, 0), false);
    Box(TEXT("Patio route plate"), FVector(-1380, -3310, 139), FVector(105, 220, 278), Steel);
    Sign(TEXT("A  >"), FVector(-1437, -3310, 196), 180, 42, ExitColor);

    Crate(TEXT("Terminal freight"), FVector(2300, -2690, 0), FVector(580, 480, 190), Terminal);
    Crate(TEXT("Terminal freight"), FVector(3130, -1355, 0), FVector(740, 580, 184), Terminal);
    Crate(TEXT("Terminal equipment cover"), FVector(2670, 1010, 0), FVector(440, 640, 250), Steel);
    Crate(TEXT("Terminal freight"), FVector(4220, -275, 0), FVector(580, 540, 167), Terminal);
    Supply(TEXT("Terminal - rifle"), FVector(2660, -1980, 25), EMarau6ItemKind::Rifle);
    Supply(TEXT("Terminal - part"), FVector(2570, -1500, 25), EMarau6ItemKind::Scrap);
    Supply(TEXT("Terminal - medkit"), FVector(3030, 100, 25), EMarau6ItemKind::Supply);
    Supply(TEXT("Terminal - part"), FVector(3770, 960, 25), EMarau6ItemKind::Scrap);
    Extraction(TEXT("B | ABRIGO"), FVector(3960, 2180, 0), true);
    Box(TEXT("Shelter direction board"), FVector(3230, 2850, 210), FVector(90, 820, 318), Terminal);
    Sign(TEXT("B  |  ABRIGO"), FVector(3178, 2850, 233), 180, 45, ExitColor);
    Sign(TEXT("ENTRADA PELO PÁTIO"), FVector(3178, 2850, 162), 180, 30);
    Box(TEXT("Shelter route plate"), FVector(3390, 1520, 111), FVector(73, 210, 222), Terminal);
    Sign(TEXT("B  >"), FVector(3348, 1520, 159), 180, 44, ExitColor);
    for (double Y : {1240., 1450., 1660.})
    {
        Box(TEXT("Shelter approach marking"), FVector(3960, Y, 1), FVector(220, 34, 2), Exit, false);
    }

    Marker(TEXT("Bot - Triagem south"), FVector(120, -1440, 30), TEXT("Marau6BotSpawn"), -150);
    Marker(TEXT("Bot - Triagem north"), FVector(570, 2310, 30), TEXT("Marau6BotSpawn"), 155);
    Marker(TEXT("Bot - Terminal"), FVector(3110, -280, 30), TEXT("Marau6BotSpawn"), -160);
    Marker(TEXT("Lookout - exposed patio"), FVector(-1210, -2350, 145), TEXT("Marau6ArenaPatioLookout"));
    Marker(TEXT("Lookout - shelter wall"), FVector(3070, 2180, 145), TEXT("Marau6ArenaShelterLookout"));

    auto* Sun = Place<ADirectionalLight>(TEXT("Terminal key light"), FVector(0, 0, 1000), FRotator(-38, -34, 0));
    Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
    Sun->GetLightComponent()->SetIntensity(4.5f);
    Sun->GetLightComponent()->SetLightColor(FLinearColor(1.f, .92f, .80f));
    auto* Fill = Place<ASkyLight>(TEXT("Terminal sky fill"), FVector(0, 0, 1500))->GetLightComponent();
    Fill->SetMobility(EComponentMobility::Movable);
    Fill->SetIntensity(.7f);
    Light(TEXT("Hangar fill"), FVector(-3670, 0, 350), HangarColor);
    for (double Y : {-550., 550.})
    {
        Light(TEXT("Hangar entrance fill"), FVector(-4180, Y, 405), FLinearColor(.73f, .88f, 1.f));
    }
    Light(TEXT("Triagem fill"), FVector(-40, 680, 470), CargoColor);
    SkyMesh(TEXT("Marau6 space sky"), TEXT("/Engine/BasicShapes/Sphere.Sphere"),
        TEXT("/Game/Marau6/Sky/M_Marau6_SpaceSky.M_Marau6_SpaceSky"), FVector::ZeroVector, 1500);
    SkyMesh(TEXT("Marau6 ochre planet"), TEXT("/Engine/BasicShapes/Plane.Plane"),
        TEXT("/Game/Marau6/Sky/M_Marau6_OchrePlanet.M_Marau6_OchrePlanet"), FVector(35000, 12000, 20000), 170);
    SkyMesh(TEXT("Marau6 blue planet"), TEXT("/Engine/BasicShapes/Plane.Plane"),
        TEXT("/Game/Marau6/Sky/M_Marau6_BluePlanet.M_Marau6_BluePlanet"), FVector(35000, -18000, 10500), 65);

    auto* Bounds = Place<ANavMeshBoundsVolume>(TEXT("Terminal navigation"), FVector(0, 0, 300));
    auto* Builder = NewObject<UCubeBuilder>();
    Builder->X = 10100;
    Builder->Y = 7500;
    Builder->Z = 1900;
    UActorFactory::CreateBrushForVolumeActor(Bounds, Builder);
    auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    if (!Nav) return false;
    Nav->OnNavigationBoundsUpdated(Bounds);
    if (auto* Mesh = Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance(FNavigationSystem::Create)))
    {
        Mesh->AgentRadius = 34;
        Mesh->AgentHeight = 192;
    }
    return true;
}

class FSaveTerminalMap : public IAutomationLatentCommand
{
public:
    FSaveTerminalMap(FAutomationTestBase& InTest, const TArray<UPackage*>& InMaterialPackages)
        : Test(InTest), MaterialPackages(InMaterialPackages) {}

    bool Update() override
    {
        UWorld* World = GEditor->GetEditorWorldContext().World();
        auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
        if (!Test.TestNotNull(TEXT("Navigation system"), Nav)) return true;
        if (FPlatformTime::Seconds() - Started > 120.0)
        {
            Test.AddError(TEXT("Terminal navigation did not settle"));
            return true;
        }
        if (!bRequested)
        {
            if (Nav->IsNavigationBuildingLocked(static_cast<uint8>(~ENavigationBuildLock::NoUpdateInEditor))) return false;
            Nav->Build();
            bRequested = true;
            return false;
        }
        if (Nav->IsNavigationBuildInProgress()) return false;

        for (const FVector Point : {FVector(-4260, 0, 0), FVector(-475, -2570, 0), FVector(3960, 2180, 0)})
        {
            FNavLocation Projected;
            if (!Test.TestTrue(TEXT("Entry and extraction centers are navigable"),
                Nav->ProjectPointToNavigation(Point, Projected, FVector(65, 65, 95)))) return true;
        }
        if (!Test.TestTrue(TEXT("Save Terminal palette"),
            UEditorLoadingAndSavingUtils::SavePackages(MaterialPackages, false))) return true;
        const FString Filename = FPaths::ProjectContentDir() / TEXT("Marau6/Arena/Lvl_Terminal.umap");
        Test.TestTrue(TEXT("Save Terminal map"), FEditorFileUtils::SaveMap(World, Filename));
        return true;
    }

private:
    FAutomationTestBase& Test;
    TArray<UPackage*> MaterialPackages;
    double Started = FPlatformTime::Seconds();
    bool bRequested = false;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCreateTerminalMap, "EditorSetup.CreateTerminalArena",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreateTerminalMap::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("Marau6AuthorTerminal")))
    {
        AddError(TEXT("Run explicitly with -Marau6AuthorTerminal to create the Terminal map."));
        return false;
    }
    if (FPaths::FileExists(FPaths::ProjectContentDir() / TEXT("Marau6/Arena/Lvl_Terminal.umap")))
    {
        AddError(TEXT("The Terminal map already exists. Preserve the existing asset before regenerating it."));
        return false;
    }
    UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
    if (!TestNotNull(TEXT("New non-partitioned map"), World)) return false;
    FArenaBuilder Builder(*World);
    if (!TestTrue(TEXT("Build Terminal arena"), Builder.Build())) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FSaveTerminalMap(*this, Builder.MaterialPackages));
    return true;
}
#endif
