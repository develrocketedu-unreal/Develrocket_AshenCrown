#include "Player/ACPlayerCharacter.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "Math/RotationMatrix.h"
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

    // 점프와 걷기 중 한쪽 설정이 잘못되어도 다른 입력은 유지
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

    const UInputAction* Walk = WalkAction.Get();
    if (!Walk)
    {
        // 캐릭터에 직접 지정하기 전의 Shift 매핑도 걷기 입력으로 사용
        const AACPlayerController* PC = GetController<AACPlayerController>();
        Walk = PC ? PC->GetLegacySprintAction() : nullptr;
    }

    if (!IsValid(Walk) || Walk == JumpAction || Walk->ValueType != EInputActionValueType::Boolean)
    {
        UE_LOG(LogACPlayerCharacter, Error, TEXT("%s requires a distinct Boolean WalkAction."), *GetName());
        return;
    }

    Input->BindAction(Walk, ETriggerEvent::Started, this, &AACPlayerCharacter::StartWalk);
    Input->BindAction(Walk, ETriggerEvent::Completed, this, &AACPlayerCharacter::StopWalk);
    Input->BindAction(Walk, ETriggerEvent::Canceled, this, &AACPlayerCharacter::StopWalk);
}


void AACPlayerCharacter::StartWalk()
{
    CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->SetWantsToWalk(true);
}


void AACPlayerCharacter::StopWalk()
{
    CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->SetWantsToWalk(false);
}


void AACPlayerCharacter::OnPlayerStateChanged(
    APlayerState* NewPlayerState,
    APlayerState* OldPlayerState
)
{
    // 빙의 해제 시 Shift 해제 이벤트가 도착하지 않아도 이전 입력과 태그 정리
    if (OldPlayerState && OldPlayerState != NewPlayerState)
    {
        CastChecked<UACPlayerMovementComponent>(GetCharacterMovement())->ResetGaitInput();
    }

    Super::OnPlayerStateChanged(NewPlayerState, OldPlayerState);
}


// 다운, 사망 및 슬라이딩 중 직접 조작 제한
bool AACPlayerCharacter::IsLocomotionInputBlocked() const
{
    const UACAbilitySystemComponent* ASC = GetACAbilitySystemComponent();

    return IsValid(ASC) &&
        (ASC->HasMatchingGameplayTag(ACGameplayTags::State_Downed) ||
         ASC->HasMatchingGameplayTag(ACGameplayTags::State_Dead) ||
         ASC->HasMatchingGameplayTag(ACGameplayTags::State_Sliding));
}


// 기본 점프 횟수와 이동 모드 검사에 플레이어 상태 조건 추가
bool AACPlayerCharacter::CanJumpInternal_Implementation() const
{
    return !IsLocomotionInputBlocked() && Super::CanJumpInternal_Implementation();
}


// 카메라의 수평 방향을 기준으로 이동
void AACPlayerCharacter::Move(const FInputActionValue& Value)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Input.Move");

    // 이동이 제한된 상태에서도 카메라 회전은 허용
    if (IsLocomotionInputBlocked())
    {
        return;
    }

    // 카메라의 상하 각도가 전후 이동 속도에 영향을 주지 않도록 Yaw만 사용
    const FVector2D Axis = Value.Get<FVector2D>();
    const FRotator YawRotation(0.0f, GetControlRotation().Yaw, 0.0f);
    const FRotationMatrix Direction(YawRotation);

    AddMovementInput(Direction.GetUnitAxis(EAxis::X), Axis.Y);
    AddMovementInput(Direction.GetUnitAxis(EAxis::Y), Axis.X);
}


// 마우스 이동량을 컨트롤러의 좌우 및 상하 회전에 반영
void AACPlayerCharacter::MouseLook(const FInputActionValue& Value)
{
    const FVector2D Axis = Value.Get<FVector2D>();

    AddControllerYawInput(Axis.X);
    AddControllerPitchInput(Axis.Y);
}
