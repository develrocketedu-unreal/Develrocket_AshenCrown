#include "ACMassInterpolation.h"

#include "ACMassReplicationSubsystem.h"
#include "Engine/World.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassNetworkFragments.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
	TAutoConsoleVariable<float> InterpSeconds(TEXT("ac.Mass.InterpSeconds"), 0.1f,
		TEXT("원격 클라이언트의 위치 보간 시간(초), 0은 즉시 적용, 최대 0.25"));
	TAutoConsoleVariable<float> SnapDistance(TEXT("ac.Mass.SnapDistance"), 600.f,
		TEXT("보간을 생략할 순간 이동 거리(cm)"));
}

bool FACMassPoseBlend::Advance(FTransform& Transform, const float DeltaSeconds)
{
	const float Step = FMath::Max(0.f, DeltaSeconds);
	if (Step >= Remaining || Remaining <= UE_SMALL_NUMBER)
	{
		Transform.SetLocation(Target);
		Transform.SetRotation(Rotation);
		Remaining = 0.f;
		return true;
	}

	const float Alpha = Step / Remaining;
	Transform.SetLocation(FMath::Lerp(Transform.GetLocation(), Target, double(Alpha)));
	Transform.SetRotation(FQuat::Slerp(Transform.GetRotation(), Rotation, double(Alpha)));
	Remaining -= Step;
	return false;
}

void UACMassReplicationSubsystem::ReceivePose(const FMassEntityHandle Entity, FTransform& Transform,
	const FVector& Position, const float Yaw, const bool bReset)
{
	const float Duration = FMath::Clamp(InterpSeconds.GetValueOnGameThread(), 0.f, 0.25f);
	const FQuat Rotation(FVector::UpVector, Yaw);
	if (bReset || Duration <= 0.f || FVector::DistSquared(Transform.GetLocation(), Position)
		> FMath::Square(double(FMath::Max(0.f, SnapDistance.GetValueOnGameThread()))))
	{
		Blends.Remove(Entity);
		Transform.SetLocation(Position);
		Transform.SetRotation(Rotation);
		return;
	}

	// 공격 등 위치와 무관한 패킷이 같은 보간을 처음부터 연장하지 않도록 목표 중복 검사
	const FACMassPoseBlend* Current = Blends.Find(Entity);
	if (Current && Current->Target == Position && Current->Rotation.Equals(Rotation, UE_SMALL_NUMBER))
	{
		return;
	}
	if (Transform.GetLocation() == Position && Transform.GetRotation().Equals(Rotation, UE_SMALL_NUMBER))
	{
		Blends.Remove(Entity);
		return;
	}
	Blends.Add(Entity, FACMassPoseBlend{ Position, Rotation, Duration });
}

UACMassInterpolationProcessor::UACMassInterpolationProcessor() : EntityQuery(*this)
{
	ExecutionFlags = int32(EProcessorExecutionFlags::Client);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	bRequiresGameThreadExecution = true;
}

void UACMassInterpolationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly);
}

void UACMassInterpolationProcessor::Execute(FMassEntityManager& Manager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_Interpolate);
	UWorld* World = Context.GetWorld();
	if (!World || World->GetNetMode() != NM_Client)
	{
		return;
	}
	auto* System = World->GetSubsystem<UACMassReplicationSubsystem>();
	if (!System || System->Blends.IsEmpty())
	{
		return;
	}

	// 수신 중 파괴된 개체의 세대 번호까지 확인하여 재사용된 슬롯과 이전 목표 분리
	auto& Blends = System->Blends;
	for (auto It = Blends.CreateIterator(); It; ++It)
	{
		if (!Manager.IsEntityValid(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
	const float Step = InterpSeconds.GetValueOnGameThread() <= 0.f ? 1.f : Context.GetDeltaTimeSeconds();
	EntityQuery.ForEachEntityChunk(Context, [&Blends, Step](FMassExecutionContext& Chunk)
	{
		auto Transforms = Chunk.GetMutableFragmentView<FTransformFragment>();
		for (auto It = Chunk.CreateEntityIterator(); It; ++It)
		{
			const FMassEntityHandle Entity = Chunk.GetEntity(It);
			if (FACMassPoseBlend* Blend = Blends.Find(Entity))
			{
				if (Blend->Advance(Transforms[It].GetMutableTransform(), Step))
				{
					Blends.Remove(Entity);
				}
			}
		}
	});
}
