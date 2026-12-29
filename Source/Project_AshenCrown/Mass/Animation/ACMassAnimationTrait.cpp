#include "ACMassAnimationTrait.h"

#include "Engine/World.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityTemplateRegistry.h"
#include "MassEntityUtils.h"
#include "MassRepresentationFragments.h"

void UACMassAnimationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	// 서버의 동작 요청과 표시 월드의 재생에 공통으로 필요한 데이터 등록
	BuildContext.RequireFragment<FTransformFragment>();
	BuildContext.AddFragment<FACMassAnimationRequestFragment>();
	FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(World);
	BuildContext.AddConstSharedFragment(Manager.GetOrCreateConstSharedFragment(Settings));

	// 리슨 호스트에는 속도 판정과 재생 상태를 모두 배치하고 전용 서버에서는 표시 데이터 제외
	if (!World.IsNetMode(NM_Client) || BuildContext.IsInspectingData())
	{
		BuildContext.AddFragment<FACMassLocomotionSampleFragment>();
	}
	if (!World.IsNetMode(NM_DedicatedServer) || BuildContext.IsInspectingData())
	{
		BuildContext.RequireFragment<FMassRepresentationFragment>();
		BuildContext.AddFragment<FACMassAnimationFragment>();
	}
}
