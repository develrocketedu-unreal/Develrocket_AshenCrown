#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ACPlayerMovementComponent.generated.h"

class UACAbilitySystemComponent;


// 달리기 입력과 실제 이동 결과를 구분하는 플레이어 이동 컴포넌트
UCLASS()
class PROJECT_ASHENCROWN_API UACPlayerMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	// 입력 유지 중 가드나 조준이 끝나면 다시 가속할 수 있도록 의도 보존
	void SetWantsToSprint(bool bNewWantsToSprint);
	bool WantsToSprint() const { return bWantsToSprint; }

	// 출발 모션은 입력과 허용 조건, 실제 달리기 판정은 현재 속도까지 확인
	bool IsSprintActive() const;
	bool IsSprinting() const;

	virtual float GetMaxSpeed() const override;

	// 이동 패킷과 위치 보정 재생에 달리기 입력 포함
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;

protected:
	// 기본 걷기 속도는 CharacterMovement의 MaxWalkSpeed 사용
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Locomotion", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 425.0f;

	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual bool ClientUpdatePositionAfterServerUpdate() override;

	virtual void OnMovementUpdated(
		float DeltaSeconds,
		const FVector& OldLocation,
		const FVector& OldVelocity
	) override;

	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EGroundGait : uint8
	{
		Blocked,
		Walk,
		Sprint
	};

	EGroundGait GetGroundGait() const;
	UACAbilitySystemComponent* GetPlayerASC() const;
	void SetSprintTagOwner(UACAbilitySystemComponent* NewOwner);

	bool bWantsToSprint = false;

	// PlayerState가 교체되어도 직접 부여한 태그 한 개만 이전 ASC에서 회수
	TWeakObjectPtr<UACAbilitySystemComponent> SprintTagOwner;
};
