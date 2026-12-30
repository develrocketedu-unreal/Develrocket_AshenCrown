#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "MassNetworkFragments.h"
#include "Misc/CommandLine.h"

namespace
{
	// 테스트 서버에서만 같은 개체를 복제 범위 밖으로 옮겼다가 되돌린다.
	void MoveCombatTarget(const TArray<FString>& Args, UWorld* World)
	{
		if (!World || !World->IsGameWorld() || World->IsNetMode(NM_Client) || World->IsNetMode(NM_Standalone) ||
			!FParse::Param(FCommandLine::Get(), TEXT("ACMassCombatTest")) || World->GetMapName() != TEXT("MassEffect_Combat") ||
			Args.Num() != 1 || (Args[0] != TEXT("far") && Args[0] != TEXT("back")))
		{
			return;
		}
		FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(*World);
		FMassEntityQuery Query(Manager.AsShared());
		Query.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
		FMassExecutionContext Context(Manager);
		Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
		{
			const auto IDs = Chunk.GetFragmentView<FMassNetworkIDFragment>();
			const auto Transforms = Chunk.GetMutableFragmentView<FTransformFragment>();
			for (auto It = Chunk.CreateEntityIterator(); It; ++It)
			{
				if (IDs[It].NetID.GetValue() == 1)
				{
					Transforms[It].GetMutableTransform().AddToTranslation(FVector(Args[0] == TEXT("far") ? 1000000. : -1000000., 0., 0.));
					break;
				}
			}
		});
	}

	FAutoConsoleCommandWithWorldAndArgs CombatRangeCommand(
		TEXT("ac.Mass.CombatRange"), TEXT("MassEffect_Combat 재진입 검증용. -ACMassCombatTest 서버에서 far 또는 back 지정"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MoveCombatTarget));
}

#endif
