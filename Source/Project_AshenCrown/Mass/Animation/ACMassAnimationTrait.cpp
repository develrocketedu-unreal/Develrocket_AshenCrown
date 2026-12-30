#include "ACMassAnimationTrait.h"

#include "Engine/World.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityTemplateRegistry.h"
#include "MassEntityUtils.h"
#include "MassRepresentationFragments.h"

namespace
{
	const FName LegacyKeys[] = { TEXT("Idle"), TEXT("Walk"), TEXT("Jog"), TEXT("Attack") };
}

FName FACMassAnimationParameters::GetKey(const int32 Index) const
{
	if (Index < 0 || Index >= NumClips())
	{
		return NAME_None;
	}
	return Clips.IsEmpty() ? LegacyKeys[Index] : Clips[Index].Key;
}

int32 FACMassAnimationParameters::FindClip(const FName Key) const
{
	if (!Key.IsNone())
	{
		for (int32 Index = 0; Index < NumClips(); ++Index)
		{
			if (GetKey(Index) == Key)
			{
				return Index;
			}
		}
	}
	return INDEX_NONE;
}

EACMassClipEnd FACMassAnimationParameters::GetEnd(const int32 Index) const
{
	return Clips.IsValidIndex(Index) ? Clips[Index].End
		: (Index == 3 ? EACMassClipEnd::Once : EACMassClipEnd::Loop);
}

double FACMassAnimationParameters::GetDuration(const int32 Index) const
{
	if (Index < 0 || Index >= NumClips())
	{
		return 0.;
	}
	return Clips.IsEmpty() ? DurationSeconds[Index] : double(Clips[Index].Seconds);
}

bool FACMassAnimationRequestFragment::PlayClip(const FACMassAnimationParameters& Settings, const FName Key,
	const double ServerWorldSeconds)
{
	const int32 Index = Settings.FindClip(Key);
	if (bDead || Index == INDEX_NONE || !FMath::IsFinite(ServerWorldSeconds) || ServerWorldSeconds < 0.)
	{
		return false;
	}
	ActionClip = static_cast<uint8>(Index);
	ActionStartSeconds = FMath::Max(UE_SMALL_NUMBER, float(ServerWorldSeconds));
	return true;
}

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
