#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/ACGameplayAbility.h"
#include "ACGA_Mobility.generated.h"

class UAnimMontage;
class UCharacterMovementComponent;


// 직업별 기동기의 발동, 비용 확정 및 취소 처리
UCLASS(Blueprintable)
class PROJECT_ASHENCROWN_API UACGA_Mobility : public UACGameplayAbility
{
    GENERATED_BODY()

public:
    UACGA_Mobility(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

    virtual bool BuildInputEventData(const AActor* Avatar, FGameplayEventData& OutData) const override;

    virtual bool CanActivateAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayTagContainer* SourceTags = nullptr,
        const FGameplayTagContainer* TargetTags = nullptr,
        FGameplayTagContainer* OptionalRelevantTags = nullptr
    ) const override;

    virtual void CancelAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        bool bReplicateCancelAbility
    ) override;

protected:
    // =========================================================
    // Mobility
    // =========================================================

    virtual void ActivateAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        const FGameplayEventData* TriggerEventData
    ) override;

    virtual void EndAbility(
        const FGameplayAbilitySpecHandle Handle,
        const FGameplayAbilityActorInfo* ActorInfo,
        const FGameplayAbilityActivationInfo ActivationInfo,
        bool bReplicateEndAbility,
        bool bWasCancelled
    ) override;

    /** 비용을 소모하기 전 직업별 발동 조건 검사 */
    UFUNCTION(BlueprintNativeEvent, Category = "AC|Mobility")
    bool CanStartMobility(ACharacter* Character) const;

    /** 비용 확정 후 직업별 동작 실행. 재정의 시 동작 완료 시점에 EndAbility 호출 */
    UFUNCTION(BlueprintNativeEvent, Category = "AC|Mobility")
    void StartMobility(ACharacter* Character, FVector Direction);

    // =========================================================
    // Directional Movement
    // =========================================================

    // 기본 방향 이동은 몽타주로 자세를 재생하고 이동 태스크로 위치 변경
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Mobility")
    TObjectPtr<UAnimMontage> MobilityMontage;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Mobility", meta = (ClampMin = "1.0", Units = "cm/s"))
    float MobilitySpeed = 650.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Mobility", meta = (ClampMin = "0.1", Units = "s"))
    float MobilityDuration = 0.65f;

private:
    UFUNCTION()
    void CancelMobility();

    UFUNCTION()
    void OnMobilityFinished();

    // 기본 방향 이동을 실행한 캐릭터에만 종료 속도 적용
    TWeakObjectPtr<UCharacterMovementComponent> ActiveMovement;
    bool bCancellingMobility = false;
};
