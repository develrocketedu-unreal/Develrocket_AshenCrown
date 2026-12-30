#include "Player/Animation/ACPlayerAnimInstance.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"


void UACPlayerAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Animation.UpdateLocomotion");

	Super::NativeUpdateAnimation(DeltaSeconds);

	const ACharacter* Character = Cast<ACharacter>(TryGetPawnOwner());
	const UCharacterMovementComponent* Movement =
		IsValid(Character) ? Character->GetCharacterMovement() : nullptr;

	// 에디터 미리보기 또는 캐릭터 교체 중 이전 이동값 제거
	if (!IsValid(Movement))
	{
		GroundSpeed = 0.0f;
		VerticalSpeed = 0.0f;
		bIsFalling = false;
		return;
	}

	// 원격 캐릭터도 동일한 기준으로 계산하도록 실제 이동 속도 사용
	const FVector Velocity = Movement->Velocity;
	GroundSpeed = static_cast<float>(Velocity.Size2D());
	VerticalSpeed = static_cast<float>(Velocity.Z);
	bIsFalling = Movement->IsFalling();
}