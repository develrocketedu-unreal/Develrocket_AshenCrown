#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Mass/AI/ACMassAIFragment.h"
#include "MassEntityTraitBase.h"
#include "MassEntityTypes.h"
#include "ACMassStatTrait.generated.h"

/** Mass Entity Config에서 직접 선택하는 기본 능력치 행 */
USTRUCT(BlueprintType)
struct PROJECT_ASHENCROWN_API FACMassStatRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "1"))
	float MaxHealth = 100.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "0"))
	float AttackPower = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "0"))
	float Defense = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "0", Units = "cm/s"))
	float MoveSpeed = 350.f;

	/** 초당 공격 횟수 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "0"))
	float AttackSpeed = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "0", Units = "cm"))
	float AttackRange = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "0", Units = "cm"))
	float CollisionRadius = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats", meta = (ClampMin = "0"))
	int32 ExpReward = 0;

	/** 생성 시 각 엔티티의 FACMassAIFragment에 복사할 초기 행동 상태 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI")
	EACUnitState UnitState = EACUnitState::March;

	const TCHAR* GetInvalidField() const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
};

/** 템플릿 생성 시 복사해 같은 능력치의 엔티티끼리 공유하는 불변 값 */
USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassStatParameters : public FMassConstSharedFragment
{
	GENERATED_BODY()

	UPROPERTY()
	FACMassStatRow Stats;
};

/** 표시와 전투 판정에서 공유하는 상태. 0은 사망으로 예약해 살아 있는 대상을 반올림으로 죽이지 않는다. */
USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassCombatFragment : public FMassFragment
{
	GENERATED_BODY()

	UPROPERTY()
	uint8 HealthByte = MAX_uint8;

	bool IsDead() const { return HealthByte == 0; }
	float GetHealthRatio() const { return float(HealthByte) / MAX_uint8; }
	void SetHealth(float Health, float MaxHealth)
	{
		HealthByte = Health <= 0.f ? 0 : uint8(FMath::Clamp(FMath::RoundToInt(Health / MaxHealth * MAX_uint8), 1, 255));
	}
};

/** 서버와 독립 실행 월드에서 개체마다 따로 관리하는 현재 체력 */
USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassHealthFragment : public FMassFragment
{
	GENERATED_BODY()

	UPROPERTY()
	float Health = 0.f;
};

UCLASS(meta = (DisplayName = "AC Mass Stat"))
class PROJECT_ASHENCROWN_API UACMassStatTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Stats", meta = (RowType = "/Script/Project_AshenCrown.ACMassStatRow"))
	FDataTableRowHandle StatRow;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
	virtual bool ValidateTemplate(const FMassEntityTemplateBuildContext& BuildContext, const UWorld& World, FAdditionalTraitRequirements& OutTraitRequirements) const override;
};
