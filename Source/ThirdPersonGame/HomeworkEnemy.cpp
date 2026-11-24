#include "HomeworkEnemy.h"
#include "ThirdPersonGameCharacter.h"
#include "Animation/AnimInstance.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Float.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Int.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Vector.h"
#include "BehaviorTree/Composites/BTComposite_Selector.h"
#include "BehaviorTree/Composites/BTComposite_Sequence.h"
#include "BehaviorTree/Tasks/BTTask_Wait.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "UObject/ConstructorHelpers.h"

namespace HomeworkAI
{
    const FName State(TEXT("State"));
    const FName Home(TEXT("Home"));
    const FName Interest(TEXT("LastKnownPosition"));
    const FName Goal(TEXT("MoveDestination"));
    const FName Target(TEXT("VisiblePlayer"));
    const FName Evidence(TEXT("VisualEvidence"));
    const FName Deadline(TEXT("InvestigationDeadline"));
    const FName LastUpdate(TEXT("LastUpdate"));
    const FName ProcessedNoise(TEXT("ProcessedNoiseTime"));

    enum EState { Patrol, Investigate, Chase };

    template<typename T>
    T* AddKey(UBlackboardData& Data, FName Name)
    {
        FBlackboardEntry& Entry = Data.Keys.AddDefaulted_GetRef();
        Entry.EntryName = Name;
        T* Key = NewObject<T>(&Data);
        Entry.KeyType = Key;
        return Key;
    }

    UBTTask_Wait* MakeWait(UBehaviorTree* Tree, float Seconds)
    {
        UBTTask_Wait* Node = NewObject<UBTTask_Wait>(Tree);
        Node->WaitTime = decltype(Node->WaitTime)(Seconds);
        Node->RandomDeviation = decltype(Node->RandomDeviation)(0.0f);
        return Node;
    }

    void AddTask(UBTCompositeNode* Parent, UBTTaskNode* Task)
    {
        Parent->Children.AddDefaulted_GetRef().ChildTask = Task;
    }

    void AddBranch(UBehaviorTree* Tree, UBTCompositeNode* Root, EState StateValue)
    {
        UBTComposite_Sequence* Branch = NewObject<UBTComposite_Sequence>(Tree);
        FBTCompositeChild& Child = Root->Children.AddDefaulted_GetRef();
        Child.ChildComposite = Branch;
        UHomeworkBTState* Condition = NewObject<UHomeworkBTState>(Tree);
        Condition->Configure(StateValue);
        Child.Decorators.Add(Condition);
        const bool bChase = StateValue == Chase;
        AddTask(Branch, MakeWait(Tree, bChase ? 0.12f : 0.22f));
        if (!bChase)
        {
            UHomeworkBTPoint* Point = NewObject<UHomeworkBTPoint>(Tree);
            Point->Configure(StateValue == Investigate);
            AddTask(Branch, Point);
        }
        UHomeworkBTMove* Move = NewObject<UHomeworkBTMove>(Tree);
        Move->Configure(bChase ? Target : Goal, bChase);
        AddTask(Branch, Move);
        AddTask(Branch, MakeWait(Tree, bChase ? 0.2f : 0.35f));
    }
}

AHomeworkEnemy::AHomeworkEnemy()
{
    GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);
    GetMesh()->SetRelativeLocation(FVector(0.0, 0.0, -96.0));
    GetMesh()->SetRelativeRotation(FRotator(0.0, -90.0, 0.0));
    static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
    static ConstructorHelpers::FClassFinder<UAnimInstance> AnimAsset(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed"));
    if (MeshAsset.Succeeded())
    {
        GetMesh()->SetSkeletalMesh(MeshAsset.Object);
    }
    if (AnimAsset.Succeeded())
    {
        GetMesh()->SetAnimInstanceClass(AnimAsset.Class);
    }
    bUseControllerRotationYaw = false;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0.0, 420.0, 0.0);
    GetCharacterMovement()->MaxWalkSpeed = 250.0f;
    AIControllerClass = AHomeworkAIController::StaticClass();
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
}

AHomeworkAIController::AHomeworkAIController()
{
    BrainComponent = CreateDefaultSubobject<UBehaviorTreeComponent>(TEXT("HomeworkBehaviorTree"));
    UAIPerceptionComponent* Sensor = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("HearingPerception"));
    UAISenseConfig_Hearing* Hearing = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
    Hearing->HearingRange = 1750.0f;
    Hearing->DetectionByAffiliation.bDetectEnemies = true;
    Hearing->DetectionByAffiliation.bDetectFriendlies = true;
    Hearing->DetectionByAffiliation.bDetectNeutrals = true;
    Hearing->SetMaxAge(2.0f);
    Sensor->ConfigureSense(*Hearing);
    Sensor->SetDominantSense(Hearing->GetSenseImplementation());
    SetPerceptionComponent(*Sensor);
    Sensor->OnTargetPerceptionUpdated.AddDynamic(this, &AHomeworkAIController::OnNoise);
}

void AHomeworkAIController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    LastNoiseTime = -1000.0;
    HomeworkTree = NewObject<UBehaviorTree>(this);
    UBlackboardData* Data = NewObject<UBlackboardData>(HomeworkTree);
    HomeworkTree->BlackboardAsset = Data;
    using namespace HomeworkAI;
    AddKey<UBlackboardKeyType_Int>(*Data, State);
    AddKey<UBlackboardKeyType_Vector>(*Data, Home);
    AddKey<UBlackboardKeyType_Vector>(*Data, Interest);
    AddKey<UBlackboardKeyType_Vector>(*Data, Goal);
    AddKey<UBlackboardKeyType_Object>(*Data, Target)->BaseClass = AActor::StaticClass();
    AddKey<UBlackboardKeyType_Float>(*Data, Evidence);
    AddKey<UBlackboardKeyType_Float>(*Data, Deadline);
    AddKey<UBlackboardKeyType_Float>(*Data, ProcessedNoise);
    AddKey<UBlackboardKeyType_Float>(*Data, LastUpdate);
    Data->UpdateKeyIDs();
    UBTComposite_Selector* Root = NewObject<UBTComposite_Selector>(HomeworkTree);
    HomeworkTree->RootNode = Root;
    Root->Services.Add(NewObject<UHomeworkBTService>(HomeworkTree));
    AddBranch(HomeworkTree, Root, Chase);
    AddBranch(HomeworkTree, Root, Investigate);
    AddBranch(HomeworkTree, Root, Patrol);
    UBlackboardComponent* Board = nullptr;
    if (UseBlackboard(Data, Board) && Board)
    {
        Board->SetValueAsVector(Home, InPawn->GetActorLocation());
        Board->SetValueAsInt(State, Patrol);
        Board->SetValueAsFloat(ProcessedNoise, -1000.0f);
        Board->SetValueAsFloat(LastUpdate, GetWorld()->GetTimeSeconds());
        RunBehaviorTree(HomeworkTree);
    }
}

void AHomeworkAIController::OnNoise(AActor* Actor, FAIStimulus Stimulus)
{
    if (Stimulus.WasSuccessfullySensed() && Cast<AThirdPersonGameCharacter>(Actor) && GetWorld())
    {
        LastNoiseLocation = Stimulus.StimulusLocation;
        LastNoiseTime = GetWorld()->GetTimeSeconds();
    }
}

UHomeworkBTState::UHomeworkBTState(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    FlowAbortMode = EBTFlowAbortMode::Both;
    BlackboardKey.AddIntFilter(this, GET_MEMBER_NAME_CHECKED(UHomeworkBTState, BlackboardKey));
    BlackboardKey.SelectedKeyName = HomeworkAI::State;
}

void UHomeworkBTState::Configure(int32 InState)
{
    ExpectedState = InState;
    const TCHAR* Names[] = {TEXT("Patrol"), TEXT("Investigate"), TEXT("Chase")};
    NodeName = Names[InState];
}

bool UHomeworkBTState::CalculateRawConditionValue(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory) const
{
    const UBlackboardComponent* Board = OwnerComp.GetBlackboardComponent();
    return Board && Board->GetValueAsInt(HomeworkAI::State) == ExpectedState;
}

void UHomeworkBTMove::Configure(FName Key, bool bChase)
{
    BlackboardKey.SelectedKeyName = Key;
    NodeName = bChase ? TEXT("Follow player across NavMesh") : TEXT("Move to reachable point");
    AcceptableRadius = decltype(AcceptableRadius)(bChase ? 85.0f : 55.0f);
    bTrackMovingGoal = decltype(bTrackMovingGoal)(bChase);
    bAllowPartialPath = decltype(bAllowPartialPath)(bChase);
}

UHomeworkBTPoint::UHomeworkBTPoint(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    NodeName = TEXT("Pick reachable point");
}

void UHomeworkBTPoint::Configure(bool bInInvestigate)
{
    bInvestigate = bInInvestigate;
    NodeName = bInvestigate ? TEXT("Search around last known position") : TEXT("Pick random patrol point around spawn");
}

EBTNodeResult::Type UHomeworkBTPoint::ExecuteTask(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory)
{
    using namespace HomeworkAI;
    const AAIController* AI = OwnerComp.GetAIOwner();
    const APawn* Pawn = AI ? AI->GetPawn() : nullptr;
    UBlackboardComponent* Board = OwnerComp.GetBlackboardComponent();
    UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(OwnerComp.GetWorld());
    if (!Pawn || !Board || !Nav)
    {
        return EBTNodeResult::Failed;
    }
    const FVector Origin = Board->GetValueAsVector(bInvestigate ? Interest : Home);
    FNavLocation Center;
    if (!Nav->ProjectPointToNavigation(Origin, Center, FVector(500.0, 500.0, 460.0)))
    {
        if (!bInvestigate || !Nav->ProjectPointToNavigation(Board->GetValueAsVector(Home), Center, FVector(250.0, 250.0, 460.0)))
        {
            return EBTNodeResult::Failed;
        }
    }
    const double Distance = FVector::Dist2D(Pawn->GetActorLocation(), Origin);
    const float Radius = bInvestigate ? FMath::Clamp(static_cast<float>(Distance * 0.35), 160.0f, 540.0f) : 850.0f;
    FNavLocation Destination;
    if (!Nav->GetRandomReachablePointInRadius(Center.Location, Radius, Destination))
    {
        return EBTNodeResult::Failed;
    }
    Board->SetValueAsVector(Goal, Destination.Location);
    return EBTNodeResult::Succeeded;
}

UHomeworkBTService::UHomeworkBTService(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    NodeName = TEXT("Assess sight, footsteps and suspicion");
    bNotifyTick = true;
    Interval = 0.18f;
    RandomDeviation = 0.0f;
}

void UHomeworkBTService::TickNode(UBehaviorTreeComponent& OwnerComp, uint8* NodeMemory, float DeltaSeconds)
{
    Super::TickNode(OwnerComp, NodeMemory, DeltaSeconds);
    using namespace HomeworkAI;
    AHomeworkAIController* AI = Cast<AHomeworkAIController>(OwnerComp.GetAIOwner());
    AHomeworkEnemy* Enemy = AI ? Cast<AHomeworkEnemy>(AI->GetPawn()) : nullptr;
    UBlackboardComponent* Board = OwnerComp.GetBlackboardComponent();
    UWorld* World = OwnerComp.GetWorld();
    if (!Enemy || !Board || !World)
    {
        return;
    }
    const float Now = World->GetTimeSeconds();
    const float Elapsed = FMath::Clamp(Now - Board->GetValueAsFloat(LastUpdate), 0.0f, 0.5f);
    Board->SetValueAsFloat(LastUpdate, Now);
    const int32 Previous = Board->GetValueAsInt(State);
    const float NoiseTime = static_cast<float>(AI->GetLastNoiseTime());
    const bool bNewNoise = NoiseTime > Board->GetValueAsFloat(ProcessedNoise) && Now - NoiseTime <= 2.0f;
    auto* Player = Cast<AThirdPersonGameCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
    const double Distance = Player ? FVector::Dist(Player->GetActorLocation(), Enemy->GetActorLocation()) : TNumericLimits<double>::Max();
    const bool bVisible = Player && Distance <= (Previous == Chase ? 1480.0 : 1120.0) && AI->LineOfSightTo(Player);
    float VisualEvidence = Board->GetValueAsFloat(Evidence);
    float SearchUntil = Board->GetValueAsFloat(Deadline);
    if (bNewNoise)
    {
        Board->SetValueAsFloat(ProcessedNoise, NoiseTime);
        Board->SetValueAsVector(Interest, AI->GetLastNoiseLocation());
        SearchUntil = FMath::Max(SearchUntil, Now + 3.5f);
    }
    int32 Next = Patrol;
    if (bVisible)
    {
        const float Gain = 1.4f - 0.85f * FMath::Clamp(static_cast<float>(Distance / 1120.0), 0.0f, 1.0f);
        VisualEvidence = FMath::Min(1.0f, VisualEvidence + Gain * Elapsed);
        Board->SetValueAsVector(Interest, Player->GetActorLocation());
        SearchUntil = Now + 4.0f;
        Next = Previous == Chase || Distance < 300.0 || VisualEvidence >= 1.0f ? Chase : Investigate;
    }
    else
    {
        VisualEvidence = FMath::Max(0.0f, VisualEvidence - 0.9f * Elapsed);
        Next = Now < SearchUntil ? Investigate : Patrol;
    }
    Board->SetValueAsFloat(Evidence, VisualEvidence);
    Board->SetValueAsFloat(Deadline, SearchUntil);
    Enemy->GetCharacterMovement()->MaxWalkSpeed = Next == Chase ? 580.0f : (Next == Investigate ? 330.0f : 250.0f);
    if (Next == Chase)
    {
        if (Board->GetValueAsObject(Target) != Player)
        {
            Board->SetValueAsObject(Target, Player);
        }
        Board->SetValueAsInt(State, Next);
    }
    else
    {
        Board->SetValueAsInt(State, Next);
        if (Board->GetValueAsObject(Target))
        {
            Board->ClearValue(Target);
        }
    }
}
