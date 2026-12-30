#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/ACGameplayAbility.h"
#include "ACMovementAbilities.generated.h"

class UAnimMontage;


// 이동 어빌리티 공통 수명 관리
UCLASS(Abstract)
class PROJECT_ASHENCROWN_API UACMovementAbility : public UACGameplayAbility
{
    GENERATED_BODY()

protected:
    // 비용 및 쿨다운 확정 후 다운과 사망에 따른 취소 이벤트 연결
    bool BeginMovementAbility();

    UFUNCTION()
    void CancelMovementAbility();
};


// Shift를 누른 동안 달리기 상태 유지
UCLASS()
class PROJECT_ASHENCROWN_API UACGA_Sprint : public UACMovementAbility
{
    GENERATED_BODY()

public:
    UACGA_Sprint(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
    virtual void ActivateAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData
    ) override;

private:
    UFUNCTION()
    void OnSprintReleased(float TimeHeld);
};


// 달리는 방향으로 일정 시간 이동하는 지상 행동
UCLASS()
class PROJECT_ASHENCROWN_API UACGA_Slide : public UACMovementAbility
{
    GENERATED_BODY()

public:
    UACGA_Slide(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

    virtual bool CanActivateAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayTagContainer* SourceTags = nullptr,
        const FGameplayTagContainer* TargetTags = nullptr,
        FGameplayTagContainer* OptionalRelevantTags = nullptr
    ) const override;

protected:
    // 캐릭터별 전신 몽타주와 실제 이동량 분리
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Slide")
    TObjectPtr<UAnimMontage> SlideMontage;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Slide", meta = (ClampMin = "1.0", Units = "cm/s"))
    float SlideSpeed = 650.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Slide", meta = (ClampMin = "0.1", Units = "s"))
    float SlideDuration = 0.65f;

    virtual void ActivateAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData
    ) override;

private:
    UFUNCTION()
    void OnSlideFinished();
};