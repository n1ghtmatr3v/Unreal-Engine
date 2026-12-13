#include "HomeworkArena.h"
#include "HomeworkEnemy.h"
#include "HomeworkFire.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Elements/PCGCreatePoints.h"
#include "Elements/PCGStaticMeshSpawner.h"
#include "Elements/PCGTransformPoints.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Materials/Material.h"
#include "MeshSelectors/PCGMeshSelectorWeighted.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationSystem.h"
#include "PCGCommon.h"
#include "PCGComponent.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGPoint.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/UObjectIterator.h"

namespace
{
    constexpr double ScatterRadius = 2100.0;
    constexpr int32 CellSize = 390;
    constexpr int32 InnerRadius = 410;

    bool Connect(UPCGGraph& Graph, UPCGNode* From, UPCGNode* To)
    {
        if (!From || !To || From->GetOutputPins().IsEmpty() || To->GetInputPins().IsEmpty())
        {
            return false;
        }
        return Graph.AddEdge(From, From->GetOutputPins()[0]->Properties.Label, To, To->GetInputPins()[0]->Properties.Label) != nullptr;
    }
}

AHomeworkArena::AHomeworkArena()
{
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    UBoxComponent* PCGBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("PCGRegion"));
    PCGBounds->SetupAttachment(RootComponent);
    PCGBounds->InitBoxExtent(FVector(ScatterRadius + 250.0, ScatterRadius + 250.0, 700.0));
    PCGBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    PCGBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
    PCGBounds->SetGenerateOverlapEvents(false);
    PCGBounds->SetCanEverAffectNavigation(false);
    PCG = CreateDefaultSubobject<UPCGComponent>(TEXT("ProceduralProps"));
    PCG->GenerationTrigger = EPCGComponentGenerationTrigger::GenerateOnDemand;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderAsset(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    Cube = CubeAsset.Object;
    Cylinder = CylinderAsset.Object;
}

void AHomeworkArena::BeginPlay()
{
    Super::BeginPlay();
    SetUpNight();
    PlaceFires();
    if (ANavMeshBoundsVolume* Bounds = GetWorld()->SpawnActor<ANavMeshBoundsVolume>(GetActorLocation(), FRotator::ZeroRotator))
    {
        UBoxComponent* Box = NewObject<UBoxComponent>(Bounds, TEXT("NavigationRegion"));
        Bounds->AddInstanceComponent(Box);
        Box->SetupAttachment(Bounds->GetRootComponent());
        Box->SetBoxExtent(FVector(2350.0, 2350.0, 700.0));
        Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Box->SetCollisionResponseToAllChannels(ECR_Ignore);
        Box->SetGenerateOverlapEvents(false);
        Box->SetCanEverAffectNavigation(false);
        Box->RegisterComponent();
        if (UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld()))
        {
            Navigation->OnNavigationBoundsUpdated(Bounds);
        }
    }
    GetWorldTimerManager().SetTimer(EnemyTimer, this, &AHomeworkArena::TrySpawnEnemy, 0.25f, true);
}

void AHomeworkArena::SetUpNight()
{
    for (TActorIterator<ADirectionalLight> Moon(GetWorld()); Moon; ++Moon)
    {
        UDirectionalLightComponent* Component = CastChecked<UDirectionalLightComponent>(Moon->GetLightComponent());
        Moon->SetActorRotation(FRotator(-23.0, -138.0, 0.0));
        Component->SetAtmosphereSunLight(false);
        Component->SetLightColor(FLinearColor(0.20f, 0.34f, 0.68f));
        Component->SetIntensity(0.22f);
    }
    for (TActorIterator<ASkyLight> Sky(GetWorld()); Sky; ++Sky)
    {
        Sky->GetLightComponent()->SetRealTimeCapture(false);
        Sky->GetLightComponent()->SetIntensity(0.027f);
    }
    for (TObjectIterator<USkyAtmosphereComponent> Atmosphere; Atmosphere; ++Atmosphere)
    {
        if (Atmosphere->GetWorld() == GetWorld())
        {
            Atmosphere->SetVisibility(false);
        }
    }
    for (TObjectIterator<UVolumetricCloudComponent> Cloud; Cloud; ++Cloud)
    {
        if (Cloud->GetWorld() == GetWorld())
        {
            Cloud->SetVisibility(false);
        }
    }
    for (TObjectIterator<UStaticMeshComponent> Mesh; Mesh; ++Mesh)
    {
        if (Mesh->GetWorld() != GetWorld())
        {
            continue;
        }
        for (UMaterialInterface* Material : Mesh->GetMaterials())
        {
            if (Material && Material->GetMaterial()->bIsSky)
            {
                Mesh->SetVisibility(false);
                break;
            }
        }
    }

    AExponentialHeightFog* Fog = nullptr;
    for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
    {
        Fog = *It;
        break;
    }
    if (!Fog)
    {
        Fog = GetWorld()->SpawnActor<AExponentialHeightFog>(GetActorLocation(), FRotator::ZeroRotator);
    }
    if (Fog)
    {
        UExponentialHeightFogComponent* Component = Fog->GetComponent();
        Component->SetFogDensity(0.026f);
        Component->SetFogHeightFalloff(0.28f);
        Component->SetFogInscatteringColor(FLinearColor(0.009f, 0.017f, 0.037f));
        Component->SetDirectionalInscatteringColor(FLinearColor(0.015f, 0.025f, 0.055f));
        Component->SetStartDistance(240.0f);
    }

    if (APostProcessVolume* Exposure = GetWorld()->SpawnActor<APostProcessVolume>())
    {
        Exposure->bUnbound = true;
        Exposure->Priority = 100.0f;
        Exposure->Settings.bOverride_AutoExposureMinBrightness = true;
        Exposure->Settings.bOverride_AutoExposureMaxBrightness = true;
        Exposure->Settings.AutoExposureMinBrightness = 0.0f;
        Exposure->Settings.AutoExposureMaxBrightness = 0.0f;
        Exposure->Settings.bOverride_AutoExposureBias = true;
        Exposure->Settings.AutoExposureBias = 0.0f;
    }
}

void AHomeworkArena::PlaceFires()
{
    struct FFirePlacement
    {
        FVector Offset;
        FLinearColor Color;
    };
    const FFirePlacement Placements[] = {
        {FVector(750, -650, 0), FLinearColor(1.0f, 0.32f, 0.065f)},
        {FVector(-920, 680, 0), FLinearColor(1.0f, 0.51f, 0.17f)},
        {FVector(830, 840, 0), FLinearColor(1.0f, 0.23f, 0.085f)}
    };
    const FVector Adjustments[] = {FVector::ZeroVector, FVector(300, 0, 0), FVector(0, -300, 0),
        FVector(-300, 0, 0), FVector(0, 300, 0), FVector(-360, -280, 0), FVector(360, 280, 0),
        FVector(-500, 300, 0), FVector(500, -300, 0)};
    const double Corner = AHomeworkFire::ZoneHalfWidth;
    const FVector Corners[] = {FVector(Corner, Corner, 0), FVector(Corner, -Corner, 0),
        FVector(-Corner, Corner, 0), FVector(-Corner, -Corner, 0)};
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(HomeworkFirePlacement), false, this);
    for (const FFirePlacement& Placement : Placements)
    {
        for (const FVector& Adjustment : Adjustments)
        {
            const FVector Candidate = GetActorLocation() + Placement.Offset + Adjustment;
            FHitResult Ground;
            if (FVector::DistSquared2D(Candidate, GetActorLocation()) < FMath::Square(330.0) ||
                AHomeworkFire::FindSafeZone(*GetWorld(), Candidate, 310.0) ||
                !GetWorld()->LineTraceSingleByChannel(Ground, Candidate + FVector(0, 0, 60), Candidate - FVector(0, 0, 650), ECC_Visibility, Query) ||
                Ground.ImpactNormal.Z < 0.93)
            {
                continue;
            }
            const FVector Floor = Ground.ImpactPoint;
            bool bFlat = true;
            for (const FVector& Offset : Corners)
            {
                FHitResult CornerHit;
                const FVector Sample = Floor + Offset;
                if (!GetWorld()->LineTraceSingleByChannel(CornerHit, Sample + FVector(0, 0, 28), Sample - FVector(0, 0, 14), ECC_Visibility, Query)
                    || FMath::Abs(CornerHit.ImpactPoint.Z - Floor.Z) > 8.0)
                {
                    bFlat = false;
                    break;
                }
            }
            if (!bFlat || GetWorld()->OverlapBlockingTestByChannel(Floor + FVector(0, 0, 76), FQuat::Identity,
                ECC_Pawn, FCollisionShape::MakeBox(FVector(Corner - 5, Corner - 5, 65)), Query))
            {
                continue;
            }
            const FTransform Transform(Floor + FVector(0, 0, 2));
            if (AHomeworkFire* Fire = GetWorld()->SpawnActorDeferred<AHomeworkFire>(
                AHomeworkFire::StaticClass(), Transform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
            {
                Fire->SetFireColor(Placement.Color);
                Fire->FinishSpawning(Transform);
                break;
            }
        }
    }
}

bool AHomeworkArena::GenerateProps()
{
    if (!Cube || !Cylinder)
    {
        return false;
    }

    const FVector Origin = GetActorLocation();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(HomeworkArena), false, this);
    FCollisionObjectQueryParams StaticObjects(ECC_WorldStatic);
    FHitResult CenterHit;
    if (!GetWorld()->LineTraceSingleByObjectType(CenterHit, Origin, Origin - FVector(0, 0, 450), StaticObjects, Query))
    {
        return false;
    }

    TArray<FPCGPoint> Points;
    constexpr int32 Seed = 42731;
    FRandomStream Random(Seed);
    const int32 HalfGrid = static_cast<int32>(ScatterRadius / CellSize);
    for (int32 X = -HalfGrid; X <= HalfGrid; ++X)
    {
        for (int32 Y = -HalfGrid; Y <= HalfGrid; ++Y)
        {
            const FVector Offset(X * CellSize + Random.FRandRange(-45, 45), Y * CellSize + Random.FRandRange(-45, 45), 0);
            if (Offset.SizeSquared2D() < FMath::Square(static_cast<double>(InnerRadius)) ||
                Offset.SizeSquared2D() > FMath::Square(ScatterRadius) || Random.FRand() > 0.62f)
            {
                continue;
            }
            FVector TraceCenter = Origin + Offset;
            TraceCenter.Z = CenterHit.ImpactPoint.Z;
            FHitResult Hit;
            if (!GetWorld()->LineTraceSingleByObjectType(Hit, TraceCenter + FVector(0, 0, 190),
                TraceCenter - FVector(0, 0, 100), StaticObjects, Query) || Hit.ImpactNormal.Z < 0.92 ||
                FMath::Abs(Hit.ImpactPoint.Z - TraceCenter.Z) > 65.0)
            {
                continue;
            }
            const double Width = Random.FRandRange(0.9f, 1.3f);
            const double Height = Random.FRandRange(1.7f, 2.5f);
            const FVector Center = Hit.ImpactPoint + FVector(0, 0, 50.0 * Height);
            if (AHomeworkFire::FindSafeZone(*GetWorld(), Center, 155.0) ||
                GetWorld()->OverlapBlockingTestByChannel(Center + FVector(0, 0, 8), FQuat::Identity, ECC_Pawn,
                FCollisionShape::MakeBox(FVector(115.0, 115.0, 50.0 * Height)), Query))
            {
                continue;
            }
            FPCGPoint& Point = Points.AddDefaulted_GetRef();
            Point.Transform = FTransform(FRotator::ZeroRotator, Center - Origin, FVector(Width, Width, Height));
            Point.Density = 1.0f;
            Point.Seed = static_cast<int32>(Random.GetUnsignedInt() & 0x7FFFFFFFu);
        }
    }
    if (Points.IsEmpty())
    {
        return false;
    }

    Graph = NewObject<UPCGGraph>(this, NAME_None, RF_Transient);
    UPCGCreatePointsSettings* Create = nullptr;
    UPCGTransformPointsSettings* Transform = nullptr;
    UPCGStaticMeshSpawnerSettings* Spawner = nullptr;
    UPCGNode* CreateNode = Graph->AddNodeOfType(Create);
    UPCGNode* TransformNode = Graph->AddNodeOfType(Transform);
    UPCGNode* SpawnNode = Graph->AddNodeOfType(Spawner);
    if (!Create || !Transform || !Spawner || !Connect(*Graph, CreateNode, TransformNode) ||
        !Connect(*Graph, TransformNode, SpawnNode) || !Connect(*Graph, SpawnNode, Graph->GetOutputNode()))
    {
        return false;
    }

    Create->CoordinateSpace = EPCGCoordinateSpace::LocalComponent;
    Create->bCullPointsOutsideVolume = false;
    Create->PointsToCreate = MoveTemp(Points);
    Transform->bAbsoluteRotation = false;
    Transform->bAbsoluteScale = false;
    Transform->RotationMin = FRotator(0.0, -30.0, 0.0);
    Transform->RotationMax = FRotator(0.0, 30.0, 0.0);
    Transform->ScaleMin = FVector::OneVector;
    Transform->ScaleMax = FVector::OneVector;
    Spawner->SetMeshSelectorType(UPCGMeshSelectorWeighted::StaticClass());
    UPCGMeshSelectorWeighted* Selector = Cast<UPCGMeshSelectorWeighted>(Spawner->MeshSelectorParameters);
    if (!Selector)
    {
        return false;
    }
    for (UStaticMesh* Mesh : {Cube.Get(), Cylinder.Get()})
    {
        FPCGMeshSelectorWeightedEntry& Entry = Selector->MeshEntries.AddDefaulted_GetRef();
        Entry.Weight = Mesh == Cube.Get() ? 3 : 2;
        Entry.Descriptor.StaticMesh = Mesh;
        Entry.Descriptor.bCanEverAffectNavigation = true;
        Entry.Descriptor.BodyInstance.SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
    }
    PCG->Seed = Seed;
    PCG->SetIsPartitioned(false);
    PCG->SetGraph(Graph);
    const FBox GenerationBounds = PCG->GetGridBounds();
    if (!GenerationBounds.IsValid || GenerationBounds.GetVolume() <= 0.0)
    {
        UE_LOG(LogTemp, Warning, TEXT("HW2: invalid PCG generation bounds"));
        GetWorldTimerManager().ClearTimer(EnemyTimer);
        return false;
    }
    PCG->Generate(true);
    return true;
}

void AHomeworkArena::TrySpawnEnemy()
{
    if (++SpawnChecks > 80)
    {
        GetWorldTimerManager().ClearTimer(EnemyTimer);
        if (bPropsReady)
        {
            UE_LOG(LogTemp, Warning, TEXT("HW3: spawned %d of 2 ghosts on the NavMesh"), GhostCount);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("HW2: PCG did not generate any obstacle instances"));
        }
        return;
    }

    if (!bPropsRequested)
    {
        bPropsRequested = GenerateProps();
        return;
    }

    TArray<UInstancedStaticMeshComponent*> Instances;
    GetComponents(Instances);
    if (PCG->IsGenerating() || !Instances.ContainsByPredicate([](const UInstancedStaticMeshComponent* Mesh)
    {
        return IsValid(Mesh) && Mesh->GetInstanceCount() > 0;
    }))
    {
        return;
    }
    bPropsReady = true;

    UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    FNavLocation OriginOnNav;
    if (!Navigation || !Navigation->ProjectPointToNavigation(GetActorLocation(), OriginOnNav, FVector(240, 240, 260)))
    {
        return;
    }
    for (int32 Try = 0; Try < 12; ++Try)
    {
        FNavLocation Point;
        if (!Navigation->GetRandomReachablePointInRadius(OriginOnNav.Location, GhostCount ? 1530.0f : 1120.0f, Point) ||
            FVector::DistSquared2D(OriginOnNav.Location, Point.Location) < FMath::Square(550.0) ||
            (GhostCount && FVector::DistSquared2D(FirstGhostSpawn, Point.Location) < FMath::Square(700.0)) ||
            AHomeworkFire::FindSafeZone(*GetWorld(), Point.Location, 70.0))
        {
            continue;
        }
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
        if (GetWorld()->SpawnActor<AHomeworkEnemy>(Point.Location + FVector(0, 0, 100), FRotator::ZeroRotator, Spawn))
        {
            if (++GhostCount == 2)
            {
                GetWorldTimerManager().ClearTimer(EnemyTimer);
            }
            else
            {
                FirstGhostSpawn = Point.Location;
            }
            return;
        }
    }
}

void UHomeworkArenaSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    if (!InWorld.IsGameWorld() || InWorld.GetNetMode() == NM_Client ||
        !InWorld.GetMapName().EndsWith(TEXT("Lvl_ThirdPerson")))
    {
        return;
    }
    for (TActorIterator<APlayerStart> It(&InWorld); It; ++It)
    {
        InWorld.SpawnActor<AHomeworkArena>(It->GetActorLocation(), FRotator::ZeroRotator);
        break;
    }
}
