#include "HomeworkArena.h"
#include "HomeworkEnemy.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Elements/PCGCreatePoints.h"
#include "Elements/PCGStaticMeshSpawner.h"
#include "Elements/PCGTransformPoints.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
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
            if (GetWorld()->OverlapBlockingTestByChannel(Center + FVector(0, 0, 8), FQuat::Identity, ECC_Pawn,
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
            UE_LOG(LogTemp, Warning, TEXT("HW2: generated props, but no usable enemy spawn point on the NavMesh"));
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
        if (!Navigation->GetRandomReachablePointInRadius(OriginOnNav.Location, 1150.0f, Point) ||
            FVector::DistSquared2D(OriginOnNav.Location, Point.Location) < FMath::Square(550.0))
        {
            continue;
        }
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
        if (GetWorld()->SpawnActor<AHomeworkEnemy>(Point.Location + FVector(0, 0, 100), FRotator::ZeroRotator, Spawn))
        {
            GetWorldTimerManager().ClearTimer(EnemyTimer);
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
