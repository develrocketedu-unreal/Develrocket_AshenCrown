#include "Player/ACPlayerCharacter.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Camera/CameraComponent.h"
#include "Character/Data/ACCharacterDefinition.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "Player/ACPlayerController.h"
#include "Player/Movement/ACPlayerMovementComponent.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

DEFINE_LOG_CATEGORY_STATIC(LogACPlayerCharacter, Log, All);


// 기본 이동 및 3인칭 카메라 설정
AACPlayerCharacter::AACPlayerCharacter(
    const FObjectInitializer& ObjectInitializer
)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<UACPlayerMovementComponent>(ACharacter::CharacterMovementComponentName))
{
    // 자유 시점에서 캐릭터는 이동 방향으로 회전
    bUseControllerRotationPitch = false;
    bUseControllerRotationYaw = false;
    bUseControllerRotationRoll = false;

    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->bOrientRotationToMovement = true;
    Movement->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
    // 가드와 조준 등 걷기 제한 상태에서 사용할 속도
    Movement->MaxWalkSpeed = 166.0f;
    Movement->JumpZVelocity = 420.0f;
    Movement->AirControl = 0.35f;

    // 주변 전황을 확인할 수 있도록 캐릭터 위쪽에 카메라 회전 중심 배치
    CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
    CameraBoom->SetupAttachment(GetRootComponent());
    CameraBoom->TargetArmLength = 550.0f;
    CameraBoom->TargetOffset = FVector(0.0f, 0.0f, 75.0f);
    CameraBoom->bUsePawnControlRotation = true;
    CameraBoom->bDoCollisionTest = true;

    // 시점 회전은 스프링 암에서 처리하고 카메라는 소켓의 회전 상속
    FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
    FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
    FollowCamera->bUsePawnControlRotation = false;
}


// 로컬 플레이어의 이동 및 시점 입력 연결
void AACPlayerCharacter::SetupPlayerInputComponent(
    UInputComponent* PlayerInputComponent
)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);

    UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent);

    if (!Input)
    {
        UE_LOG(LogACPlayerCharacter, Error, TEXT("%s requires Enhanced Input."), *GetName());
        return;
    }

    // 잘못된 축 타입 또는 동일 액션의 중복 지정 방지
    if (!IsValid(MoveAction) || !IsValid(MouseLookAction) ||
        MoveAction == MouseLookAction ||
        MoveAction->ValueType != EInputActionValueType::Axis2D ||
        MouseLookAction->ValueType != EInputActionValueType::Axis2D)
    {
        UE_LOG(
            LogACPlayerCharacter,
            Error,
            TEXT("%s requires distinct Axis2D actions. Move=%s MouseLook=%s"),
            *GetName(),
            *GetNameSafe(MoveAction.Get()),
            *GetNameSafe(MouseLookAction.Get())
        );

        return;
    }

    Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AACPlayerCharacter::Move);
    Input->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &AACPlayerCharacter::MouseLook);

    // 점프 설정에 오류가 있어도 나머지 이동 입력 유지
    if (!IsValid(JumpAction) || JumpAction->ValueType != EInputActionValueType::Boolean)
    {
        UE_LOG(LogACPlayerCharacter, Error, TEXT("%s requires a Boolean JumpAction."), *GetName());
    }
    else
    {
        Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
        Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
        Input->BindAction(JumpAction, ETriggerEvent::Canceled, this, &ACharacter::StopJumping);
    }

    // 전력질주가 없는 직업도 Ctrl 걷기 사용
    AACPlayerController* PC = GetController<AACPlayerController>();
    const UInputAction* Walk = WalkModifierAction.Get();
    if (!Walk && PC)
    {
        Walk = PC->GetOrCreateDefaultWalkAction();
    }

    if (!IsValid(Walk) || Walk == JumpAction || Walk->ValueType != EInputActionValueType::Boolean)
    {
        UE_LOG(LogACPlayerCharacter, Error, TEXT("%s requires a distinct Boolean walk action."), *GetName());
    }
    else
    {
        Input->BindAction(Walk, ETriggerEvent::Started, this, &AACPlayerCharacter::StartWalk);
        Input->BindAction(Walk, ETriggerEvent::Completed, this, &AACPlayerCharacter::StopWalk);
        Input->BindAction(Walk, ETriggerEvent::Canceled, this, &AACPlayerCharacter::StopWalk);
    }

    if (!SupportsSprint())
    {
        return;
    }

    const UInputAction* Sprint = SprintAction.Get();
    if (!Sprint)
    {
        // 캐릭터에 직접 지정하기 전의 Shift 매핑도 재사용
        Sprint = PC ? PC->GetLegacySprintAction() : nullptr;
    }

    if (!IsValid(Sprint) || Sprint == JumpAction || Sprint == Walk || Sprint->ValueType != EInputActionValueType::Boolean)
    {
        UE_LOG(LogACPlayerCharacter, Error, TEXT("%s requires a distinct Boolean SprintAction."), *GetName());
        return;
    }

    Input->BindAction(Sprint, ETriggerEvent::Started, this, &AACPlayerCharacter::StartSprint);
    Input->BindAction(Sprint, ETriggerEvent::Completed, this, &AACPlayerCharacter::StopSprint);
    Input->BindAction(Sprint, ETriggerEvent::Canceled, this, &AACPlayerCharacter::StopSprint);
}


bool AACPlayerCharacter::SupportsSprint() const
{
    return IsValid(CharacterDefinition) && CharacterDefinition->bCanSprint;
}


void AACPlayerCharacter::StartWalk()
{
    CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->SetWantsToWalk(true);
}


void AACPlayerCharacter::StopWalk()
{
    CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->SetWantsToWalk(false);
}


void AACPlayerCharacter::StartSprint()
{
    CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->SetWantsToSprint(true);
}


void AACPlayerCharacter::StopSprint()
{
    CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->SetWantsToSprint(false);
}


void AACPlayerCharacter::OnPlayerStateChanged(
    APlayerState* NewPlayerState,
    APlayerState* OldPlayerState
)
{
    // 빙의 해제 시 Ctrl 및 Shift 해제 이벤트가 누락돼도 이전 입력과 태그 정리
    if (OldPlayerState && OldPlayerState != NewPlayerState)
    {
        CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->ResetGaitInput();
    }

    Super::OnPlayerStateChanged(NewPlayerState, OldPlayerState);
}


// 다운, 사망 및 기동기 사용 중 일반 이동과 점프 제한
bool AACPlayerCharacter::IsLocomotionInputBlocked() const
{
    const UACAbilitySystemComponent* ASC = GetACAbilitySystemComponent();

    return IsValid(ASC) &&
        (ASC->HasMatchingGameplayTag(ACGameplayTags::State_Downed) ||
         ASC->HasMatchingGameplayTag(ACGameplayTags::State_Dead) ||
         ASC->HasMatchingGameplayTag(ACGameplayTags::State_UsingMobility));
}


// 기본 점프 횟수와 이동 모드 검사에 플레이어 상태 조건 추가
bool AACPlayerCharacter::CanJumpInternal_Implementation() const
{
    return !IsLocomotionInputBlocked() && Super::CanJumpInternal_Implementation();
}


// 이동과 기동기에 동일한 카메라 기준 적용
FVector AACPlayerCharacter::ToWorldMoveInput(const FInputActionValue& Value) const
{
    const FVector2D Axis = Value.Get<FVector2D>();
    const FRotator YawRotation(0.0f, GetControlRotation().Yaw, 0.0f);
    return YawRotation.RotateVector(FVector(Axis.Y, Axis.X, 0.0));
}


FVector AACPlayerCharacter::GetMoveInputDirection() const
{
    const APlayerController* PC = GetController<APlayerController>();
    const UEnhancedPlayerInput* Input = PC ? Cast<UEnhancedPlayerInput>(PC->PlayerInput) : nullptr;
    if (!Input || !IsValid(MoveAction) || MoveAction->ValueType != EInputActionValueType::Axis2D)
    {
        return FVector::ZeroVector;
    }

    return ToWorldMoveInput(Input->GetActionValue(MoveAction)).GetSafeNormal2D();
}


void AACPlayerCharacter::Move(const FInputActionValue& Value)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Input.Move");

    // 이동이 제한된 상태에서도 카메라 회전은 허용
    if (IsLocomotionInputBlocked())
    {
        return;
    }

    AddMovementInput(ToWorldMoveInput(Value));
}


// 마우스 이동량을 컨트롤러의 좌우 및 상하 회전에 반영
void AACPlayerCharacter::MouseLook(const FInputActionValue& Value)
{
    const FVector2D Axis = Value.Get<FVector2D>();

    AddControllerYawInput(Axis.X);
    AddControllerPitchInput(Axis.Y);
}
