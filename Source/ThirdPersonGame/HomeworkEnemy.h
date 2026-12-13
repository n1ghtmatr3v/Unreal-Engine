#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "BehaviorTree/BTService.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BehaviorTree/Decorators/BTDecorator_BlackboardBase.h"
#include "BehaviorTree/Tasks/BTTask_MoveTo.h"
#include "GameFramework/Character.h"
#include "Perception/AIPerceptionTypes.h"
#include "HomeworkEnemy.generated.h"

class UAIPerceptionComponent;
class UBehaviorTree;
class UMaterialInterface;
class UMaterialInstanceDynamic;

UCLASS()
class AHomeworkEnemy : public ACharacter
{
    GENERATED_BODY()

public:
    AHomeworkEnemy();
    void ReceiveTorchLight(float Elapsed);
    bool IsBanished() const { return Health <= 0.0f; }

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

private:
    UPROPERTY()
    TObjectPtr<UMaterialInterface> GhostMaterial;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> GhostVisual;

    static constexpr float MaxHealth = 100.0f;
    static constexpr float DissolveDuration = 1.65f;
    float Health = MaxHealth;
    float DamageFlash = 0.0f;
    float DissolveTime = 0.0f;
};

UCLASS()
class AHomeworkAIController : public AAIController
{
    GENERATED_BODY()

public:
    AHomeworkAIController();
    const FVector& GetLastNoiseLocation() const { return LastNoiseLocation; }
    double GetLastNoiseTime() const { return LastNoiseTime; }

protected:
    virtual void OnPossess(APawn* InPawn) override;

private:
    UFUNCTION()
    void OnNoise(AActor* Actor, FAIStimulus Stimulus);

    UPROPERTY(Transient)
    TObjectPtr<UBehaviorTree> HomeworkTree;

    FVector LastNoiseLocation = FVector::ZeroVector;
    double LastNoiseTime = -1000.0;
};

UCLASS()
class UHomeworkBTState : public UBTDecorator_BlackboardBase
{
    GENERATED_BODY()

public:
    UHomeworkBTState(const FObjectInitializer& ObjectInitializer);
    void Configure(int32 InState);

protected:
    virtual bool CalculateRawConditionValue(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) const override;

private:
    UPROPERTY()
    int32 ExpectedState = 0;
};

UCLASS()
class UHomeworkBTMove : public UBTTask_MoveTo
{
    GENERATED_BODY()

public:
    void Configure(FName Key, bool bChase);
};

UCLASS()
class UHomeworkBTPoint : public UBTTaskNode
{
    GENERATED_BODY()

public:
    UHomeworkBTPoint(const FObjectInitializer& ObjectInitializer);
    void Configure(int32 InState);

protected:
    virtual EBTNodeResult::Type ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) override;

private:
    UPROPERTY()
    int32 BranchState = 0;
};

UCLASS()
class UHomeworkBTService : public UBTService
{
    GENERATED_BODY()

public:
    UHomeworkBTService(const FObjectInitializer& ObjectInitializer);

protected:
    virtual void TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds) override;
};
