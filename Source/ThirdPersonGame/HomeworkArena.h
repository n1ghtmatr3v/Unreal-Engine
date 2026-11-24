#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "TimerManager.h"
#include "HomeworkArena.generated.h"

class UPCGComponent;
class UPCGGraph;
class UStaticMesh;

UCLASS()
class AHomeworkArena final : public AActor
{
    GENERATED_BODY()

public:
    AHomeworkArena();

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY()
    TObjectPtr<UPCGComponent> PCG;

    UPROPERTY(Transient)
    TObjectPtr<UPCGGraph> Graph;

    UPROPERTY()
    TObjectPtr<UStaticMesh> Cube;

    UPROPERTY()
    TObjectPtr<UStaticMesh> Cylinder;

    FTimerHandle EnemyTimer;
    int32 SpawnChecks = 0;
    bool bPropsRequested = false;
    bool bPropsReady = false;

    bool GenerateProps();
    void TrySpawnEnemy();
};

UCLASS()
class UHomeworkArenaSubsystem final : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
};
