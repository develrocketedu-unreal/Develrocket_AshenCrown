#include "ACMassReplicationBudget.h"

#if UE_REPLICATION_COMPILE_SERVER_CODE

#include "ProfilingDebugging/CpuProfilerTrace.h"

void FACMassReplicationBudget::BeginGather(const uint64 Frame)
{
	// 같은 프레임의 여러 청크가 하나의 후보 목록을 공유하도록 첫 호출에서만 초기화
	if (GatherFrame != Frame)
	{
		GatherFrame = Frame;
		Candidates.Reset();
		bHasBatch = true;
	}
}

void FACMassReplicationBudget::Observe(const uint32 ID, const float DistanceSq,
	const bool bCombat, const bool bImportant, const double NextCheck)
{
	Candidates.Add({ID, DistanceSq, NextCheck, bCombat, bImportant});
}

void FACMassReplicationBudget::Plan(const FACMassReplicationLimits& Limits,
	const TMap<FMassNetworkID, FMassReplicatedAgentHandle>& Live)
{
	if (!bHasBatch)
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_PlanConnection);
	bHasBatch = false;

	// Mass 처리 횟수와 복제 주기의 차이를 고려해 수집한 후보 묶음마다 한 번만 새 권한 부여
	Grants.Reset();
	Grants.Reserve(FMath::Min(Candidates.Num(), Limits.Capacity));
	Due.Reset();
#if !UE_BUILD_SHIPPING
	Stats.Candidates = Candidates.Num();
	Stats.Combat = Stats.Important = 0;
	Checks = 0;
#endif
	for (FCandidate& Candidate : Candidates)
	{
		Candidate.bPresent = Live.Contains(FMassNetworkID(Candidate.ID));
		// 경계에서 유사한 거리의 대상이 반복 교체되지 않도록 기존 일반 개체에만 거리 여유 적용
		if (Candidate.bPresent && !Candidate.bCombat && !Candidate.bImportant)
		{
			const float Distance = FMath::Sqrt(Candidate.DistanceSq);
			Candidate.DistanceSq = FMath::Square(FMath::Max(0.f, Distance - Limits.RetentionCm));
		}
#if !UE_BUILD_SHIPPING
		Stats.Combat += int32(Candidate.bCombat);
		Stats.Important += int32(Candidate.bImportant);
#endif
	}

	// 청크 순서와 무관하게 근접 여부, 중요도, 거리, ID 순으로 우선순위 결정
	Candidates.Sort([](const FCandidate& A, const FCandidate& B)
	{
		if (A.bCombat != B.bCombat) return A.bCombat;
		if (A.bImportant != B.bImportant) return A.bImportant;
		if (A.DistanceSq != B.DistanceSq) return A.DistanceSq < B.DistanceSq;
		return A.ID < B.ID;
	});

	const int32 Target = FMath::Min(Limits.Capacity, Candidates.Num());
	int32 RemainingAdds = Limits.AddsPerUpdate - UnwrittenAdds.Num();
#if !UE_BUILD_SHIPPING
	Stats.Waiting = 0;
#endif
	// 선정한 대상 중 기존 개체는 검사 대기열에 등록하고 신규 개체는 남은 추가 한도만큼 허용
	ChangeLimit = Limits.PoseChecksPerUpdate;
	for (int32 Index = 0; Index < Target; ++Index)
	{
		const FCandidate& Candidate = Candidates[Index];
		if (Candidate.bPresent)
		{
			Grants.Add(Candidate.ID, EGrant::Keep);
			Due.Add(Candidate);
		}
		else
		{
#if !UE_BUILD_SHIPPING
			++Stats.Waiting;
#endif
			if (RemainingAdds > 0)
			{
				Grants.Add(Candidate.ID, EGrant::Admit);
				--RemainingAdds;
			}
		}
	}

	// 원거리 개체의 장기 지연을 줄이기 위해 LOD별 다음 검사 시각이 이른 순서로 정렬
	if (Due.Num() > ChangeLimit)
	{
		Due.Sort([](const FCandidate& A, const FCandidate& B)
		{
			if (A.NextCheck != B.NextCheck) return A.NextCheck < B.NextCheck;
			if (A.bCombat != B.bCombat) return A.bCombat;
			if (A.bImportant != B.bImportant) return A.bImportant;
			return A.ID < B.ID;
		});
	}
	// 검사 한도의 절반까지 근접·중요 대상에 우선 배정하고 남은 횟수는 기한순으로 배분
	int32 Slots = ChangeLimit;
	int32 Reserved = (ChangeLimit + 1) / 2;
	if (Due.Num() > ChangeLimit)
	{
		for (const FCandidate& Candidate : Due)
		{
			if (Candidate.bCombat || Candidate.bImportant)
			{
				Grants.FindChecked(Candidate.ID) = EGrant::CheckPose;
				--Slots;
				if (--Reserved == 0)
				{
					break;
				}
			}
		}
	}
	for (const FCandidate& Candidate : Due)
	{
		if (Slots == 0)
		{
			break;
		}
		EGrant& Grant = Grants.FindChecked(Candidate.ID);
		if (Grant == EGrant::Keep)
		{
			Grant = EGrant::CheckPose;
			--Slots;
		}
	}
#if !UE_BUILD_SHIPPING
	Stats.Selected = Target;
	Stats.PeakOverflow = FMath::Max(Stats.PeakOverflow, Stats.Combat - Limits.Capacity);
#endif
}

bool FACMassReplicationBudget::TryAdmit(const uint32 ID, const int32 CurrentCount, const int32 Capacity)
{
	// 교체할 기존 항목과 삭제 확인 대기분을 고려해 빈자리가 있을 때만 등록
	EGrant* Grant = Grants.Find(ID);
	if (!Grant || *Grant != EGrant::Admit || CurrentCount >= Capacity - HeldSlots())
	{
		return false;
	}
	*Grant = EGrant::Keep;
	UnwrittenAdds.Add(ID);
#if !UE_BUILD_SHIPPING
	Stats.Waiting = FMath::Max(0, Stats.Waiting - 1);
	Stats.PeakAdds = FMath::Max(Stats.PeakAdds, UnwrittenAdds.Num());
#endif
	return true;
}

bool FACMassReplicationBudget::TryCheckPose(const uint32 ID)
{
	EGrant* Grant = Grants.Find(ID);
	if (!Grant || *Grant != EGrant::CheckPose || UnwrittenChanges.Num() >= ChangeLimit)
	{
		return false;
	}
	// 같은 복제 주기 안에서 동일 개체의 중복 검사 방지
	*Grant = EGrant::Keep;
#if !UE_BUILD_SHIPPING
	Stats.PeakChecks = FMath::Max(Stats.PeakChecks, ++Checks);
#endif
	return true;
}

void FACMassReplicationBudget::NoteChanged(const uint32 ID)
{
	// 신규 등록에 포함된 개체를 제외하고 직렬화 전까지 변경된 ID만 한 번씩 집계
	if (!UnwrittenAdds.Contains(ID))
	{
		UnwrittenChanges.Add(ID);
	}
#if !UE_BUILD_SHIPPING
	Stats.PeakChanged = FMath::Max(Stats.PeakChanged, UnwrittenChanges.Num());
#endif
}

void FACMassReplicationBudget::Forget(const uint32 ID, const bool bRemoved)
{
	// 생성 대기 중 파괴되거나 범위를 벗어난 개체의 전송 권한과 대기 기록 제거
	Grants.Remove(ID);
	const bool bWasUnwritten = UnwrittenAdds.Remove(ID) != 0;
	UnwrittenChanges.Remove(ID);
	if (bRemoved && !bWasUnwritten)
	{
		++Retired;
	}
}

void FACMassReplicationBudget::ConfirmRemovals(const uint32 Through)
{
	// 해당 연결에서 실제로 제거한 누적 범위 안의 응답만 반영
	if (Through - Confirmed <= Retired - Confirmed)
	{
		Confirmed = Through;
	}
}

void FACMassReplicationBudget::ResetEmpty()
{
	// 마지막 엔티티 제거 시 전송 대기열만 비우고 미확인 삭제 수와 최고 기록 유지
	Grants.Reset();
	Candidates.Reset();
	Due.Reset();
	UnwrittenAdds.Reset();
	UnwrittenChanges.Reset();
	bHasBatch = false;
	GatherFrame = MAX_uint64;
#if !UE_BUILD_SHIPPING
	Stats.Candidates = Stats.Combat = Stats.Important = Stats.Selected = Stats.Waiting = 0;
#endif
}

void FACMassReplicationBudget::OnDeltaWritten()
{
	// 원격 수신 확인과 별개로 직렬화가 끝난 추가·변경 기록 초기화
	UnwrittenAdds.Reset();
	UnwrittenChanges.Reset();
}

#endif
