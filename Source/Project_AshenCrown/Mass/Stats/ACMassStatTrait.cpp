#include "ACMassStatTrait.h"

#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntityTemplateRegistry.h"
#include "MassEntityUtils.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

DEFINE_LOG_CATEGORY_STATIC(LogACMassStats, Log, All);

const TCHAR* FACMassStatRow::GetInvalidField() const
{
	if (!FMath::IsFinite(MaxHealth) || MaxHealth < 1.f) return TEXT("MaxHealth");
	if (!FMath::IsFinite(AttackPower) || AttackPower < 0.f) return TEXT("AttackPower");
	if (!FMath::IsFinite(Defense) || Defense < 0.f) return TEXT("Defense");
	if (!FMath::IsFinite(MoveSpeed) || MoveSpeed < 0.f) return TEXT("MoveSpeed");
	if (!FMath::IsFinite(AttackSpeed) || AttackSpeed < 0.f) return TEXT("AttackSpeed");
	if (!FMath::IsFinite(AttackRange) || AttackRange < 0.f) return TEXT("AttackRange");
	if (!FMath::IsFinite(CollisionRadius) || CollisionRadius < 0.f) return TEXT("CollisionRadius");
	if (ExpReward < 0) return TEXT("ExpReward");
	return nullptr;
}

#if WITH_EDITOR
EDataValidationResult FACMassStatRow::IsDataValid(FDataValidationContext& Context) const
{
	if (const TCHAR* Field = GetInvalidField())
	{
		Context.AddError(FText::FromString(FString::Printf(TEXT("%s 값이 유효하지 않습니다. 최대 체력은 1 이상, 나머지는 0 이상의 유한한 값이어야 합니다."), Field)));
		return EDataValidationResult::Invalid;
	}
	return EDataValidationResult::Valid;
}
#endif

void UACMassStatTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	// 에디터에서 Trait 구성을 조사할 때는 테이블 선택 전에도 제공할 타입을 노출
	if (BuildContext.IsInspectingData())
	{
		BuildContext.AddConstSharedFragment(FConstSharedStruct::Make<FACMassStatParameters>());
		BuildContext.AddFragment<FACMassCombatFragment>();
		BuildContext.AddFragment<FACMassHealthFragment>();
		BuildContext.AddFragment<FACMassAIFragment>();
		return;
	}

	const UDataTable* Table = StatRow.DataTable;
	if (!Table || Table->GetRowStruct() != FACMassStatRow::StaticStruct())
	{
		UE_LOG(LogACMassStats, Error, TEXT("%s: Stat Row에 AC Mass Stat Row 테이블을 지정하세요. Table=%s"), *GetPathName(), *GetPathNameSafe(Table));
		return;
	}
	const FACMassStatRow* Row = Table->FindRow<FACMassStatRow>(StatRow.RowName, TEXT("ACMassStatTrait"), false);
	if (!Row)
	{
		UE_LOG(LogACMassStats, Error, TEXT("%s: 스탯 행을 찾을 수 없습니다. Table=%s Row=%s"), *GetPathName(), *Table->GetPathName(), *StatRow.RowName.ToString());
		return;
	}
	if (const TCHAR* Field = Row->GetInvalidField())
	{
		UE_LOG(LogACMassStats, Error, TEXT("%s: 유효하지 않은 스탯입니다. Table=%s Row=%s Field=%s"), *GetPathName(), *Table->GetPathName(), *StatRow.RowName.ToString(), Field);
		return;
	}

	FACMassStatParameters Parameters;
	Parameters.Stats = *Row;
	FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(World);
	BuildContext.AddConstSharedFragment(Manager.GetOrCreateConstSharedFragment(Parameters));
	BuildContext.AddFragment<FACMassCombatFragment>();

	// 원격 클라이언트에서 복제 범위 재진입을 최대 체력으로 오인하지 않도록 권한 월드에서만 초기화
	if (!World.IsNetMode(NM_Client))
	{
		BuildContext.AddFragment_GetRef<FACMassHealthFragment>().Health = Row->MaxHealth;
		BuildContext.AddFragment_GetRef<FACMassAIFragment>().UnitState = Row->UnitState;
	}
}

bool UACMassStatTrait::ValidateTemplate(const FMassEntityTemplateBuildContext& BuildContext, const UWorld& World, FAdditionalTraitRequirements& OutTraitRequirements) const
{
	return BuildContext.GetConstSharedFragment<FACMassStatParameters>() != nullptr;
}
