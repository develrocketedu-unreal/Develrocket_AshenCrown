#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ACPlayerMovementComponent.generated.h"

class UACAbilitySystemComponent;


// 걷기와 전력질주 입력, 실제 이동 상태 및 스태미나 관리
UCLASS()
class PROJECT_ASHENCROWN_API UACPlayerMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UACPlayerMovementComponent(const FObjectInitializer& ObjectInitializer);

	// Ctrl을 우선 적용해도 누르고 있는 Shift 입력은 보존
	void SetWantsToWalk(bool bNewWantsToWalk);
	bool WantsToWalk() const { return bWantsToWalk; }
	void SetWantsToSprint(bool bNewWantsToSprint);
	bool WantsToSprint() const { return bWantsToSprint; }
	void ResetGaitInput();

	// 출발 모션은 두 달리기에 공통 적용, 전력질주 판정은 실제 속도까지 확인
	bool IsRunActive() const;
	bool IsSprinting() const;

	virtual float GetMaxSpeed() const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// 이동 패킷과 위치 보정 재생에 걷기 및 전력질주 입력 포함
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	// 걷기 제한 상태에서는 CharacterMovement의 MaxWalkSpeed 사용
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Locomotion", meta = (ClampMin = "0.0", Units = "cm/s"))
	float RunSpeed = 425.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Locomotion", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 600.0f;

	// 전력질주를 지원하는 직업의 초당 자원 소모량 및 회복량
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Stamina", meta = (ClampMin = "0.0"))
	float SprintCostPerSecond = 20.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Stamina", meta = (ClampMin = "0.0"))
	float StaminaRegenPerSecond = 15.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Stamina", meta = (ClampMin = "0.0", Units = "s"))
	float StaminaRegenDelay = 1.0f;

	// 소진 후 전력질주를 다시 허용하는 최대 스태미나 대비 회복 비율
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Stamina", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float SprintResumeRatio = 0.2f;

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
		Run,
		Sprint
	};

	EGroundGait GetGroundGait() const;
	UACAbilitySystemComponent* GetPlayerASC() const;
	void SetSprintTagOwner(UACAbilitySystemComponent* NewOwner);
	void UpdateSprintStamina(float DeltaSeconds);

	// 원격 캐릭터의 걷기와 달리기 출발 모션 선택
	UPROPERTY(Replicated)
	bool bWantsToWalk = false;

	UPROPERTY(Replicated)
	bool bWantsToSprint = false;

	// 자원 수치를 받지 않는 원격 캐릭터에도 소진 여부 동기화
	UPROPERTY(Replicated)
	bool bSprintExhausted = false;

	// 서버에서만 관리하는 스태미나 회복 대기 시간
	float RecoveryDelayRemaining = 0.0f;

	// PlayerState가 교체되어도 직접 부여한 태그 한 개만 이전 ASC에서 회수
	TWeakObjectPtr<UACAbilitySystemComponent> SprintTagOwner;
};
