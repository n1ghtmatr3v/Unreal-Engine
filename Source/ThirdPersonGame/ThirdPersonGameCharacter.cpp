// Copyright Epic Games, Inc. All Rights Reserved.

#include "ThirdPersonGameCharacter.h"
#include "HomeworkFire.h"
#include "Engine/LocalPlayer.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Controller.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputActionValue.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputCoreTypes.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "ThirdPersonGame.h"
#include "Perception/AISense_Hearing.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

AThirdPersonGameCharacter::AThirdPersonGameCharacter()
{
	PrimaryActorTick.bCanEverTick = true;

	// Set size for collision capsule
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);
		
	// Don't rotate when the controller rotates. Let that just affect the camera.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	// Configure character movement
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

	// Note: For faster iteration times these variables, and many more, can be tweaked in the Character Blueprint
	// instead of recompiling to adjust them
	GetCharacterMovement()->JumpZVelocity = 500.f;
	GetCharacterMovement()->AirControl = 0.35f;
	GetCharacterMovement()->MaxWalkSpeed = WalkSpeed;
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.f;
	GetCharacterMovement()->BrakingDecelerationWalking = 2000.f;
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;

	// Create a camera boom (pulls in towards the player if there is a collision)
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 400.0f;
	CameraBoom->bUsePawnControlRotation = true;

	// Create a follow camera
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	TorchHandle = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TorchHandle"));
	TorchHandle->SetupAttachment(RootComponent);
	TorchHandle->SetRelativeLocation(FVector(30, 47, 21));
	TorchHandle->SetRelativeRotation(FRotator(12, 0, -8));
	TorchHandle->SetRelativeScale3D(FVector(0.10, 0.10, 0.55));
	TorchHandle->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TorchHandle->SetCanEverAffectNavigation(false);

	TorchFlame = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TorchFlame"));
	TorchFlame->SetupAttachment(TorchHandle);
	TorchFlame->SetRelativeLocation(FVector(0, 0, 59));
	TorchFlame->SetRelativeScale3D(FVector(2.0, 2.0, 0.49));
	TorchFlame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TorchFlame->SetCanEverAffectNavigation(false);
	TorchFlame->SetCastShadow(false);

	TorchLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("TorchLight"));
	TorchLight->SetupAttachment(TorchHandle);
	TorchLight->SetRelativeLocation(FVector(0, 0, 75));
	TorchLight->SetMobility(EComponentMobility::Movable);
	TorchLight->SetIntensityUnits(ELightUnits::Lumens);
	TorchLight->SetLightColor(FLinearColor(1.0f, 0.46f, 0.15f));
	TorchLight->SetSourceRadius(9.0f);
	TorchLight->SetVisibility(false);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> HandleAsset(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> FlameAsset(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Metal(TEXT("/Game/Homework3/Materials/M_BrazierMetal.M_BrazierMetal"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Glow(TEXT("/Game/Homework3/Materials/M_FireGlow.M_FireGlow"));
	TorchHandle->SetStaticMesh(HandleAsset.Object);
	TorchHandle->SetMaterial(0, Metal.Object);
	TorchFlame->SetStaticMesh(FlameAsset.Object);
	TorchFlame->SetMaterial(0, Glow.Object);

	Stamina = MaxStamina;

	// Note: The skeletal mesh and anim blueprint references on the Mesh component (inherited from Character) 
	// are set in the derived blueprint asset named ThirdPersonCharacter (to avoid direct content references in C++)
}

void AThirdPersonGameCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// Create the homework input actions and mapping context in native code. This
	// keeps the template's original binary assets untouched and safe to load.
	SprintAction = NewObject<UInputAction>(this, TEXT("IA_Sprint"));
	SprintAction->ValueType = EInputActionValueType::Boolean;

	InteractionAction = NewObject<UInputAction>(this, TEXT("IA_Interaction"));
	InteractionAction->ValueType = EInputActionValueType::Boolean;
	TorchAction = NewObject<UInputAction>(this, TEXT("IA_Torch"));
	TorchAction->ValueType = EInputActionValueType::Boolean;

	HomeworkMappingContext = NewObject<UInputMappingContext>(this, TEXT("IMC_Homework"));
	HomeworkMappingContext->MapKey(SprintAction, EKeys::LeftShift);
	HomeworkMappingContext->MapKey(InteractionAction, EKeys::E);
	HomeworkMappingContext->MapKey(TorchAction, EKeys::F);
}

void AThirdPersonGameCharacter::BeginPlay()
{
	Super::BeginPlay();
	TorchMaterial = TorchFlame->CreateDynamicMaterialInstance(0);
	UpdateTorchVisuals();

	if (APlayerController* PlayerController = Cast<APlayerController>(Controller))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
		{
			if (HomeworkMappingContext)
			{
				Subsystem->AddMappingContext(HomeworkMappingContext, 1);
			}
		}
	}

}

void AThirdPersonGameCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bTorchLit)
	{
		TorchFuel = FMath::Max(0.0f, TorchFuel - DeltaSeconds);
		bTorchLit = TorchFuel > 0.0f;
		UpdateTorchVisuals();
	}

	if (bIsSprinting)
	{
		Stamina = FMath::Max(0.0f, Stamina - StaminaDrainRate * DeltaSeconds);

		NextSprintNoise -= DeltaSeconds;
		if (NextSprintNoise <= 0.0f && GetVelocity().SizeSquared2D() >= FMath::Square(250.0f) && GetCharacterMovement()->IsMovingOnGround())
		{
			UAISense_Hearing::ReportNoiseEvent(this, GetActorLocation(), 1.0f, this, 1750.0f, TEXT("Sprint"));
			NextSprintNoise = 0.45f;
		}

		if (Stamina <= 0.0f)
		{
			bStaminaExhausted = true;
			SetSprinting(false);
		}
	}
	else
	{
		Stamina = FMath::Min(MaxStamina, Stamina + StaminaRecoveryRate * DeltaSeconds);
	}

	if (GEngine && IsLocallyControlled())
	{
		GEngine->AddOnScreenDebugMessage(
			1,
			0.0f,
			FColor::Cyan,
			FString::Printf(TEXT("Stamina: %.0f / %.0f"), Stamina, MaxStamina));
		GEngine->AddOnScreenDebugMessage(3, 0.0f, FColor(255, 187, 98),
			FString::Printf(TEXT("F  Torch %s   |   Fuel %d%%"), bTorchLit ? TEXT("ON") : TEXT("OFF"),
				FMath::CeilToInt(100.0f * TorchFuel / MaxTorchFuel)));
		const AHomeworkFire* Fire = AHomeworkFire::FindSafeZone(*GetWorld(), GetActorLocation());
		if (Fire)
		{
			GEngine->AddOnScreenDebugMessage(4, 0.0f, FColor(255, 215, 150),
				Fire->CanRefillAt(*this) ? TEXT("SAFE ZONE   |   E  Refill torch") : TEXT("SAFE ZONE"));
		}
	}
}

void AThirdPersonGameCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// Set up action bindings
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent)) {
		
		// Jumping
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

		// Moving
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AThirdPersonGameCharacter::Move);
		EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AThirdPersonGameCharacter::Look);

		// Looking
		EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &AThirdPersonGameCharacter::Look);

		// Sprinting
		if (SprintAction)
		{
			EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Started, this, &AThirdPersonGameCharacter::StartSprint);
			EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Completed, this, &AThirdPersonGameCharacter::StopSprint);
			EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Canceled, this, &AThirdPersonGameCharacter::StopSprint);
		}

		// Interaction
		if (InteractionAction)
		{
			EnhancedInputComponent->BindAction(InteractionAction, ETriggerEvent::Started, this, &AThirdPersonGameCharacter::Interact);
		}
		if (TorchAction)
		{
			EnhancedInputComponent->BindAction(TorchAction, ETriggerEvent::Started, this, &AThirdPersonGameCharacter::ToggleTorch);
		}
	}
	else
	{
		UE_LOG(LogThirdPersonGame, Error, TEXT("'%s' Failed to find an Enhanced Input component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(this));
	}
}

void AThirdPersonGameCharacter::StartSprint()
{
	if (!bStaminaExhausted && Stamina > 0.0f)
	{
		NextSprintNoise = 0.0f;
		SetSprinting(true);
	}
}

void AThirdPersonGameCharacter::StopSprint()
{
	bStaminaExhausted = false;
	SetSprinting(false);
}

void AThirdPersonGameCharacter::Interact()
{
	OnInteractionTriggered.AddUniqueDynamic(this, &AThirdPersonGameCharacter::RefillTorch);
	OnInteractionTriggered.Broadcast();
}

void AThirdPersonGameCharacter::ToggleTorch()
{
	bTorchLit = !bTorchLit && TorchFuel > 0.0f;
	UpdateTorchVisuals();
}

void AThirdPersonGameCharacter::UpdateTorchVisuals()
{
	const float FuelFraction = TorchFuel / MaxTorchFuel;
	TorchLight->SetVisibility(bTorchLit);
	TorchLight->SetIntensity(FMath::Lerp(460.0f, 2700.0f, FuelFraction));
	TorchLight->SetAttenuationRadius(FMath::Lerp(275.0f, 660.0f, FuelFraction));
	if (TorchMaterial)
	{
		TorchMaterial->SetScalarParameterValue(TEXT("Glow"), bTorchLit ? FMath::Lerp(1.1f, 7.0f, FuelFraction) : 0.0f);
	}
}

bool AThirdPersonGameCharacter::IsTorchLighting(const AActor& Target) const
{
	const FVector Source = TorchLight->GetComponentLocation();
	const FVector Torso = Target.GetActorLocation() + FVector(0, 0, 22);
	if (!bTorchLit || FVector::DistSquared(Source, Torso) > FMath::Square(TorchLight->AttenuationRadius))
	{
		return false;
	}
	FCollisionQueryParams Query(SCENE_QUERY_STAT(HomeworkTorchLineOfSight), false, this);
	Query.AddIgnoredActor(&Target);
	return !GetWorld()->LineTraceTestByChannel(Source, Torso, ECC_Visibility, Query);
}

void AThirdPersonGameCharacter::RefillTorch()
{
	const AHomeworkFire* Fire = AHomeworkFire::FindSafeZone(*GetWorld(), GetActorLocation());
	if (Fire && Fire->CanRefillAt(*this))
	{
		TorchFuel = MaxTorchFuel;
		UpdateTorchVisuals();
	}
}

void AThirdPersonGameCharacter::SetSprinting(bool bNewIsSprinting)
{
	bIsSprinting = bNewIsSprinting;
	GetCharacterMovement()->MaxWalkSpeed = bIsSprinting ? SprintSpeed : WalkSpeed;
}

void AThirdPersonGameCharacter::Move(const FInputActionValue& Value)
{
	// input is a Vector2D
	FVector2D MovementVector = Value.Get<FVector2D>();

	// route the input
	DoMove(MovementVector.X, MovementVector.Y);
}

void AThirdPersonGameCharacter::Look(const FInputActionValue& Value)
{
	// input is a Vector2D
	FVector2D LookAxisVector = Value.Get<FVector2D>();

	// route the input
	DoLook(LookAxisVector.X, LookAxisVector.Y);
}

void AThirdPersonGameCharacter::DoMove(float Right, float Forward)
{
	if (GetController() != nullptr)
	{
		// find out which way is forward
		const FRotator Rotation = GetController()->GetControlRotation();
		const FRotator YawRotation(0, Rotation.Yaw, 0);

		// get forward vector
		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);

		// get right vector 
		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		// add movement 
		AddMovementInput(ForwardDirection, Forward);
		AddMovementInput(RightDirection, Right);
	}
}

void AThirdPersonGameCharacter::DoLook(float Yaw, float Pitch)
{
	if (GetController() != nullptr)
	{
		// add yaw and pitch input to controller
		AddControllerYawInput(Yaw);
		AddControllerPitchInput(Pitch);
	}
}

void AThirdPersonGameCharacter::DoJumpStart()
{
	// signal the character to jump
	Jump();
}

void AThirdPersonGameCharacter::DoJumpEnd()
{
	// signal the character to stop jumping
	StopJumping();
}
