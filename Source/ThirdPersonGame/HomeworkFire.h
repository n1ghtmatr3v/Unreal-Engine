#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HomeworkFire.generated.h"

class UBoxComponent;
class UMaterialInterface;
class UPointLightComponent;
class UStaticMesh;

// The fire's floor markers, collision and NavMesh exclusion share this footprint.
UCLASS()
class AHomeworkFire final : public AActor
{
    GENERATED_BODY()

public:
    AHomeworkFire();
    void SetFireColor(const FLinearColor& Color);
    bool CanRefillAt(const APawn& Pawn) const;
    bool IsInside(const FVector& Position, double Margin = 0.0) const;
    static const AHomeworkFire* FindSafeZone(const UWorld& World, const FVector& Position, double Margin = 0.0);
    static constexpr double ZoneHalfWidth = 205.0;
    static constexpr ECollisionChannel GhostChannel = ECC_GameTraceChannel1;

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY()
    TObjectPtr<UBoxComponent> Barrier;

    UPROPERTY()
    TObjectPtr<UPointLightComponent> Light;

    UPROPERTY()
    TObjectPtr<UStaticMesh> Cylinder;

    UPROPERTY()
    TObjectPtr<UStaticMesh> Cone;

    UPROPERTY()
    TObjectPtr<UStaticMesh> Cube;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> Metal;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> Glow;

    FLinearColor FireColor = FLinearColor(1.0f, 0.32f, 0.065f);
    void AddPiece(UStaticMesh* Mesh, UMaterialInterface* Material, FVector Position, FVector Scale, float Yaw = 0.0f);
};
