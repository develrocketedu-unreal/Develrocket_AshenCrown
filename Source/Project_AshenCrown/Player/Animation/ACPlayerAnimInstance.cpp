#include "Player/Animation/ACPlayerAnimInstance.h"

#include "GameFramework/Character.h"
#include "Player/Movement/ACPlayerMovementComponent.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
	// 정지 직전의 미세한 속도 변화로 출발과 정지가 번갈아 발생하는 현상 방지
	constexpr float StartMoveSpeed = 15.0f;
	constexpr float StopMoveSpeed = 5.0f;
	constexpr float RunMemorySeconds = 0.20f;
}


void UACPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Animation.UpdateLocomotion");

	Super::NativeUpdateAnimation(DeltaSeconds);

	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	const UACPlayerMovementComponent* Movement = IsValid(Character)
		? Cast<UACPlayerMovementComponent>(Character->GetCharacterMovement())
		: nullptr;

	// 에디터 미리보기 또는 캐릭터 교체 중 이전 이동값 제거
	if (!IsValid(Movement))
	{
		GroundSpeed = 0.0f;
		VerticalSpeed = 0.0f;
		bIsFalling = false;
		bRunActive = false;
		bIsSprinting = false;
		bIsMoving = false;
		bStartMove = false;
		bStopMove = false;
		RunMemory = 0.0f;
		return;
	}

	// 원격 캐릭터도 동일한 기준으로 계산하도록 실제 이동 속도 사용
	const FVector Velocity = Movement->Velocity;
	GroundSpeed = static_cast<float>(Velocity.Size2D());
	VerticalSpeed = static_cast<float>(Velocity.Z);
	bIsFalling = Movement->IsFalling();
	bRunActive = Movement->IsRunActive();
	bIsSprinting = Movement->IsSprinting();

	const bool bWasMoving = bIsMoving;
	bIsMoving = bWasMoving ? GroundSpeed > StopMoveSpeed : GroundSpeed >= StartMoveSpeed;
	bStartMove = Movement->IsMovingOnGround() && !bWasMoving && bIsMoving;
	bStopMove = Movement->IsMovingOnGround() && bWasMoving && !bIsMoving;

	// 이전 달리기 기록을 다음 출발이나 공중 동작에 사용하지 않도록 초기화
	if (!Movement->IsMovingOnGround() || bStartMove)
	{
		RunMemory = 0.0f;
	}

	// Shift를 누르지 않은 기본 달리기에서도 감속 직전의 RunStop 선택 유지
	const bool bRunning = bRunActive && GroundSpeed > Movement->MaxWalkSpeed;
	RunMemory = bRunning ? RunMemorySeconds : FMath::Max(0.0f, RunMemory - DeltaSeconds);
}
