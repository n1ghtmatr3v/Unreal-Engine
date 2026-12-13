#include "HomeworkFire.h"

#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NavAreas/NavArea_Null.h"
#include "NavModifierComponent.h"
#include "UObject/ConstructorHelpers.h"

AHomeworkFire::AHomeworkFire()
{
    const FVector ZoneExtent(ZoneHalfWidth, ZoneHalfWidth, 275.0);
    Barrier = CreateDefaultSubobject<UBoxComponent>(TEXT("GhostExclusion"));
    SetRootComponent(Barrier);
    Barrier->SetBoxExtent(ZoneExtent);
    Barrier->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Barrier->SetCollisionObjectType(ECC_WorldDynamic);
    Barrier->SetCollisionResponseToAllChannels(ECR_Ignore);
    Barrier->SetCollisionResponseToChannel(GhostChannel, ECR_Block);
    Barrier->SetGenerateOverlapEvents(false);
    // The modifier cuts the NavMesh without making this box walkable geometry.
    Barrier->SetCanEverAffectNavigation(false);
    UNavModifierComponent* Modifier = CreateDefaultSubobject<UNavModifierComponent>(TEXT("SafeZoneNavModifier"));
    Modifier->FailsafeExtent = ZoneExtent;
    Modifier->SetAreaClass(UNavArea_Null::StaticClass());

    Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("BrazierLight"));
    Light->SetupAttachment(Barrier);
    Light->SetRelativeLocation(FVector(0, 0, 105));
    Light->SetMobility(EComponentMobility::Movable);
    Light->SetIntensityUnits(ELightUnits::Lumens);
    Light->SetIntensity(4200.0f);
    Light->SetAttenuationRadius(740.0f);
    Light->SetSourceRadius(14.0f);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderAsset(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeAsset(TEXT("/Engine/BasicShapes/Cone.Cone"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeAsset(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> MetalAsset(TEXT("/Game/Homework3/Materials/M_BrazierMetal.M_BrazierMetal"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> GlowAsset(TEXT("/Game/Homework3/Materials/M_FireGlow.M_FireGlow"));
    Cylinder = CylinderAsset.Object;
    Cone = ConeAsset.Object;
    Cube = CubeAsset.Object;
    Metal = MetalAsset.Object;
    Glow = GlowAsset.Object;
}

void AHomeworkFire::SetFireColor(const FLinearColor& Color)
{
    FireColor = Color;
    Light->SetLightColor(Color);
}

void AHomeworkFire::BeginPlay()
{
    Super::BeginPlay();
    SetFireColor(FireColor);

    UMaterialInstanceDynamic* Flame = Glow ? UMaterialInstanceDynamic::Create(Glow, this) : nullptr;
    UMaterialInstanceDynamic* Marker = Glow ? UMaterialInstanceDynamic::Create(Glow, this) : nullptr;
    if (Flame && Marker)
    {
        Flame->SetVectorParameterValue(TEXT("FireColor"), FireColor);
        Flame->SetScalarParameterValue(TEXT("Glow"), 6.0f);
        Marker->SetVectorParameterValue(TEXT("FireColor"), FireColor);
        Marker->SetScalarParameterValue(TEXT("Glow"), 0.75f);
    }

    AddPiece(Cylinder, Metal, FVector(0, 0, 8), FVector(0.82, 0.82, 0.16));
    AddPiece(Cylinder, Metal, FVector(0, 0, 32), FVector(0.24, 0.24, 0.5));
    AddPiece(Cylinder, Metal, FVector(0, 0, 61), FVector(0.68, 0.68, 0.17));
    AddPiece(Cylinder, Flame, FVector(0, 0, 70), FVector(0.55, 0.55, 0.05));
    AddPiece(Cone, Flame, FVector(0, 0, 85), FVector(0.38, 0.34, 0.44));
    AddPiece(Cone, Flame, FVector(-18, 12, 78), FVector(0.22, 0.18, 0.26), 45.0f);
    AddPiece(Cone, Flame, FVector(16, -12, 80), FVector(0.18, 0.21, 0.29), 20.0f);

    for (double Sign : {-1.0, 1.0})
    {
        AddPiece(Cube, Marker, FVector(Sign * ZoneHalfWidth, 0, 3), FVector(0.045, 4.1, 0.045));
        AddPiece(Cube, Marker, FVector(0, Sign * ZoneHalfWidth, 3), FVector(4.1, 0.045, 0.045));
    }
}

void AHomeworkFire::AddPiece(UStaticMesh* Mesh, UMaterialInterface* Material, FVector Position, FVector Scale, float Yaw)
{
    UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(this);
    Piece->SetupAttachment(Barrier);
    Piece->SetStaticMesh(Mesh);
    if (Material)
    {
        Piece->SetMaterial(0, Material);
    }
    Piece->SetRelativeTransform(FTransform(FRotator(0, Yaw, 0), Position, Scale));
    Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Piece->SetCanEverAffectNavigation(false);
    Piece->SetCastShadow(false);
    Piece->RegisterComponent();
}

bool AHomeworkFire::IsInside(const FVector& Position, double Margin) const
{
    const FVector Offset = Position - GetActorLocation();
    const double Edge = ZoneHalfWidth + Margin;
    return FMath::Abs(Offset.X) <= Edge && FMath::Abs(Offset.Y) <= Edge && FMath::Abs(Offset.Z) <= 275.0;
}

bool AHomeworkFire::CanRefillAt(const APawn& Pawn) const
{
    if (!IsInside(Pawn.GetActorLocation()) || FVector::DistSquared2D(Pawn.GetActorLocation(), GetActorLocation()) > FMath::Square(165.0))
    {
        return false;
    }
    return !GetWorld()->LineTraceTestByChannel(Pawn.GetPawnViewLocation(), Light->GetComponentLocation(),
        ECC_Visibility, FCollisionQueryParams(SCENE_QUERY_STAT(HomeworkFireInteraction), false, &Pawn));
}

const AHomeworkFire* AHomeworkFire::FindSafeZone(const UWorld& World, const FVector& Position, double Margin)
{
    for (TActorIterator<AHomeworkFire> Fire(&World); Fire; ++Fire)
    {
        if (Fire->IsInside(Position, Margin))
        {
            return *Fire;
        }
    }
    return nullptr;
}
