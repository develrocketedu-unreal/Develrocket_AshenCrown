#include "ACMassReplicationBudget.h"

#if UE_REPLICATION_COMPILE_SERVER_CODE

#include "ProfilingDebugging/CpuProfilerTrace.h"

void FACMassReplicationBudget::BeginGather(const uint64 Frame, const bool bFixedRoster)
{
	// 같은 프레임의 여러 청크가 하나의 후보 목록을 공유하도록 첫 호출에서만 초기화
	if (GatherFrame != Frame)
	{
		GatherFrame = Frame;
		Candidates.Reset();
		bHasBatch = true;
		bOnlyFixedRoster = bFixedRoster;
	}
	else
	{
		// 같은 접속자에게 일반 청크가 하나라도 있으면 기존 전투·교체 여유 유지
		bOnlyFixedRoster &= bFixedRoster;
	}
}

void FACMassReplicationBudget::Observe(const uint32 ID, const float DistanceSq,
	const bool bCombat, const bool bImportant, const double NextCheck,
	const bool bDestination, const bool bAttacker, const bool bCombatChanged)
{
	Candidates.Add({ID, DistanceSq, NextCheck, bCombat, bImportant, bDestination, bAttacker, bCombatChanged});
}

int32 FACMassReplicationBudget::AllocateBandwidth(const FACMassReplicationLimits& Limits,
	const int32 Waiting, const double Now)
{
	LastPlan = Now;
	ByteLimit = Limits.DeltaBudgetBytes;
	const bool bThrottled = ByteLimit > 0 && (Now < PressureUntil || HeldSlots() > Limits.SwapBatch * 2);
	// 초기 진입·대량 재등록에만 짧은 추가 허용 구간 적용, 큰 델타 이후에는 한동안 감속
	if (!bThrottled && Waiting > Limits.AddsPerUpdate && Limits.BurstAdds > Limits.AddsPerUpdate && Now >= NextBurst)
	{
		BurstUntil = Now + 0.4;
		NextBurst = Now + 1.;
	}
	const bool bBurst = !bThrottled && Now < BurstUntil && Waiting > Limits.AddsPerUpdate;
	int32 Adds = bBurst ? Limits.BurstAdds : Limits.AddsPerUpdate;
	ChangeLimit = Limits.PoseChecksPerUpdate;
	if (bThrottled)
	{
		Adds = FMath::Max(1, Adds / 2);
		ChangeLimit = FMath::Max(1, ChangeLimit / 2);
	}
#if !UE_BUILD_SHIPPING
	Stats.BurstPlans += int32(bBurst);
	Stats.ThrottledPlans += int32(bThrottled);
	Stats.CheckLimit = ChangeLimit;
	Stats.AddLimit = Adds;
#endif
	return FMath::Max(0, Adds - UnwrittenAdds.Num());
}

void FACMassReplicationBudget::Plan(const FACMassReplicationLimits& Limits,
	const TMap<FMassNetworkID, FMassReplicatedAgentHandle>& Live, const double Now)
{
	if (!bHasBatch)
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_PlanConnection);
	bHasBatch = false;
	Grants.Reset();
	Grants.Reserve(FMath::Min(Candidates.Num(), Limits.Capacity));
	Due.Reset();
#if !UE_BUILD_SHIPPING
	Stats.Candidates = Candidates.Num();
	Stats.Combat = Stats.Important = Stats.Waiting = Stats.Delayed = 0;
	Stats.PlannedRetires = 0;
	Stats.OldestWaitMs = 0.;
	Checks = 0;
	CombatIDs.Reset();
	MissingCombat.Reset();
	PendingIDs.Reset();
#endif
	int32 UrgentCount = 0;
	for (FCandidate& C : Candidates)
	{
		C.bPresent = Live.Contains(FMassNetworkID(C.ID));
		UrgentCount += int32(C.IsUrgent());
		if (C.bPresent && !C.IsUrgent() && !C.bImportant && !C.bDestination)
		{
			const float Distance = FMath::Sqrt(C.DistanceSq);
			C.DistanceSq = FMath::Square(FMath::Max(0.f, Distance - Limits.RetentionCm));
		}
#if !UE_BUILD_SHIPPING
		Stats.Important += int32(C.bImportant);
		if (C.bCombat)
		{
			++Stats.Combat;
			CombatIDs.Add(C.ID);
			if (!C.bPresent)
			{
				MissingCombat.Add(C.ID);
			}
		}
#endif
	}

	// 공격 중인 적, 근접 개체, 중요 태그, 확정 목적지, 일반 순으로 정렬
	Candidates.Sort([](const FCandidate& A, const FCandidate& B)
	{
		if (A.bAttacker != B.bAttacker) return A.bAttacker;
		if (A.bCombat != B.bCombat) return A.bCombat;
		if (A.bImportant != B.bImportant) return A.bImportant;
		if (A.bDestination != B.bDestination) return A.bDestination;
		if (A.DistanceSq != B.DistanceSq) return A.DistanceSq < B.DistanceSq;
		return A.ID < B.ID;
	});

	// 교체할 후보가 없는 고정 대열에서만 빈자리 사용. 전송량과 미확인 삭제 제한은 그대로 유지
	const bool bFitsRoster = bOnlyFixedRoster && Candidates.Num() <= Limits.Capacity;
	const int32 Target = bFitsRoster ? Candidates.Num() : FMath::Min3(Candidates.Num(), Limits.Capacity, FMath::Max(Limits.NormalTarget(), UrgentCount));
	int32 Waiting = 0;
	int32 UrgentWaiting = 0;
	int32 DestinationWaiting = 0;
	int32 ReadyToLeave = 0;
	for (int32 Index = 0; Index < Candidates.Num(); ++Index)
	{
		FCandidate& C = Candidates[Index];
		if (Index < Target)
		{
			OutsideSince.Remove(C.ID);
			if (!C.bPresent)
			{
				++Waiting;
				UrgentWaiting += int32(C.IsUrgent());
				DestinationWaiting += int32(C.bDestination && !C.IsUrgent());
#if !UE_BUILD_SHIPPING
				PendingIDs.Add(C.ID);
				const double Start = WaitingSince.FindOrAdd(C.ID, Now);
				Stats.OldestWaitMs = FMath::Max(Stats.OldestWaitMs, (Now - Start) * 1000.);
#endif
			}
		}
		else if (C.bPresent)
		{
			// 순위 복귀 시 타이머 초기화, 실제 파괴와 복제 범위 이탈에는 유예 미적용
			const double Start = OutsideSince.FindOrAdd(C.ID, Now);
			C.bRetirable = Now - Start >= Limits.RetentionSeconds;
			ReadyToLeave += int32(C.bRetirable);
#if !UE_BUILD_SHIPPING
			Stats.Delayed += int32(!C.bRetirable);
#endif
		}
	}

	// 확인 대기분과 아직 전송하지 않은 변경분도 용량 및 전송 예산에 포함
	const int32 Active = Live.Num();
	const int32 Free = FMath::Max(0, Limits.Capacity - Active - HeldSlots());
	int32 Adds = FMath::Min(Free, AllocateBandwidth(Limits, Waiting, Now));
	const int32 UrgentAdds = FMath::Min(Adds, UrgentWaiting);
	const int32 SpareForNormal = FMath::Max(0, Free - (bFitsRoster ? 0 : Limits.CombatReserve) - UrgentAdds);
	const int32 Refill = FMath::Max(0, Target - Active - UrgentAdds);
	int32 NormalAdds = FMath::Min(SpareForNormal, Refill + FMath::Min(ReadyToLeave, Limits.SwapBatch));

	// 전투로 상한까지 찬 경우에만 우선 퇴출, 이미 비운 자리는 확인 전까지 다시 비우지 않는 처리
	int32 Forced = FMath::Min(Limits.SwapBatch, FMath::Max(0, UrgentWaiting - (Limits.Capacity - Active)));
	// 왕복 확인이 느린 연결은 확정 목적지에 한해 다음 한 묶음의 퇴출을 미리 시작
	const double Clock = FPlatformTime::Seconds();
	const bool bSlow = Clock < SlowUntil || (HeldSlots() > 0 && Clock - HeldSince >= 0.15);
	const int32 Advance = bSlow ? FMath::Min(Limits.SwapBatch, DestinationWaiting) : 0;
	const int32 Floor = FMath::Max(FMath::Min(UrgentCount, Target), Target - Advance);
	const int32 Surplus = Active - Floor;
#if !UE_BUILD_SHIPPING
	Stats.PreloadPlans += int32(Floor < Target);
#endif
	// 상한이 1인 설정에서는 선등록 자리가 없으므로 유예 후 한 자리씩 교체
	const int32 SingleSwap = int32(Limits.Capacity == 1 && Active == 1 && Waiting > 0 && ReadyToLeave > 0);
	int32 Retires = FMath::Min(Limits.SwapBatch, FMath::Max3(Forced, Surplus, SingleSwap));
	for (int32 Index = Candidates.Num() - 1; Index >= Target; --Index)
	{
		const FCandidate& C = Candidates[Index];
		if (!C.bPresent)
		{
			continue;
		}
		// 이번 계획에서 새로 허용한 수를 기존 목록의 퇴출 근거로 사용하지 않는 선등록 방식
		if (Retires > 0 && (C.bRetirable || Forced > 0) && !UnwrittenAdds.Contains(C.ID))
		{
			--Retires;
			Forced = FMath::Max(0, Forced - 1);
#if !UE_BUILD_SHIPPING
			++Stats.PlannedRetires;
#endif
			continue;
		}
		Grants.Add(C.ID, EGrant::Keep);
		Due.Add(C);
	}
	for (int32 Index = 0; Index < Target; ++Index)
	{
		const FCandidate& C = Candidates[Index];
		if (C.bPresent)
		{
			Grants.Add(C.ID, EGrant::Keep);
			Due.Add(C);
		}
		else if (Adds > 0 && (C.IsUrgent() || NormalAdds > 0))
		{
			Grants.Add(C.ID, EGrant::Admit);
			--Adds;
			NormalAdds -= int32(!C.IsUrgent());
		}
	}
	SchedulePoses();
#if !UE_BUILD_SHIPPING
	Stats.Target = Target;
	Stats.Selected = Grants.Num();
	Stats.Waiting = Waiting;
	Stats.PeakWaitMs = FMath::Max(Stats.PeakWaitMs, Stats.OldestWaitMs);
	Stats.CombatMissing = MissingCombat.Num();
	Stats.MissingID = MissingCombat.IsEmpty() ? 0 : *MissingCombat.CreateConstIterator();
	Stats.PeakCombatMissing = FMath::Max(Stats.PeakCombatMissing, Stats.CombatMissing);
	Stats.PeakOverflow = FMath::Max(Stats.PeakOverflow, Stats.Combat - Limits.Capacity);
	// 대기열 이탈 후 다시 후보가 되는 ID의 이전 대기 시간 제거
	for (auto It = WaitingSince.CreateIterator(); It; ++It)
	{
		if (!PendingIDs.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
#endif
}

void FACMassReplicationBudget::SchedulePoses()
{
	// 원거리 개체의 장기 지연을 줄이기 위해 LOD별 다음 검사 시각이 이른 순서로 정렬
	if (Due.Num() > ChangeLimit)
	{
		Due.Sort([](const FCandidate& A, const FCandidate& B)
		{
			if (A.NextCheck != B.NextCheck) return A.NextCheck < B.NextCheck;
			if (A.bAttacker != B.bAttacker) return A.bAttacker;
			if (A.bCombat != B.bCombat) return A.bCombat;
			if (A.bImportant != B.bImportant) return A.bImportant;
			return A.ID < B.ID;
		});
	}
	// 절반은 전투 상태 변화와 근접·중요 대상에 우선 배정한다. 연속 피격 중에도 나머지는 기한순으로 유지한다.
	int32 Slots = ChangeLimit;
	int32 Reserved = (ChangeLimit + 1) / 2;
	if (Due.Num() > ChangeLimit)
	{
		auto Prioritize = [&](bool bChanges)
		{
			for (const FCandidate& Candidate : Due)
			{
				if (Candidate.bCombatChanged != bChanges) continue;
				if (!bChanges && !Candidate.IsUrgent() && !Candidate.bImportant && !Candidate.bDestination) continue;
				Grants.FindChecked(Candidate.ID) = EGrant::CheckPose;
				--Slots;
				if (--Reserved == 0) break;
			}
		};
		Prioritize(true);
		if (Reserved > 0) Prioritize(false);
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
	WaitingSince.Remove(ID);
	if (MissingCombat.Remove(ID))
	{
		Stats.CombatMissing = MissingCombat.Num();
		Stats.MissingID = MissingCombat.IsEmpty() ? 0 : *MissingCombat.CreateConstIterator();
	}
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
	OutsideSince.Remove(ID);
#if !UE_BUILD_SHIPPING
	WaitingSince.Remove(ID);
#endif
	const bool bWasUnwritten = UnwrittenAdds.Remove(ID) != 0;
	UnwrittenChanges.Remove(ID);
	if (bRemoved && !bWasUnwritten)
	{
		++Retired;
		if (HeldSlots() == 1)
		{
			HeldSince = FPlatformTime::Seconds();
		}
#if !UE_BUILD_SHIPPING
		Stats.PeakHeld = FMath::Max(Stats.PeakHeld, HeldSlots());
#endif
	}
}

void FACMassReplicationBudget::ConfirmRemovals(const uint32 Through)
{
	// 해당 연결에서 실제로 제거한 누적 범위 안의 응답만 반영
	if (Through - Confirmed <= Retired - Confirmed)
	{
		if (Confirmed != Through)
		{
			const double Now = FPlatformTime::Seconds();
			if (Now - HeldSince >= 0.15)
			{
				SlowUntil = Now + 1.;
			}
#if !UE_BUILD_SHIPPING
			Stats.PeakConfirmMs = FMath::Max(Stats.PeakConfirmMs, (Now - HeldSince) * 1000.);
#endif
			HeldSince = Now;
		}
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
	OutsideSince.Reset();
	bHasBatch = false;
	GatherFrame = MAX_uint64;
#if !UE_BUILD_SHIPPING
	CombatIDs.Reset();
	MissingCombat.Reset();
	WaitingSince.Reset();
	PendingIDs.Reset();
	Stats.CombatMissing = Stats.MissingID = Stats.Target = Stats.Delayed = Stats.PlannedRetires = 0;
	Stats.OldestWaitMs = 0.;
	Stats.Candidates = Stats.Combat = Stats.Important = Stats.Selected = Stats.Waiting = 0;
#endif
}

void FACMassReplicationBudget::OnDeltaWritten(const int32 Bytes)
{
	// 실제 Fast Array의 직렬화 크기를 기준으로 다음 갱신 한도 조절
	if (ByteLimit > 0 && Bytes > ByteLimit)
	{
		PressureUntil = LastPlan + 0.25;
		BurstUntil = 0.;
	}
#if !UE_BUILD_SHIPPING
	Stats.LastBytes = Bytes;
#endif
	// 원격 수신 확인과 별개로 직렬화가 끝난 추가·변경 기록 초기화
	UnwrittenAdds.Reset();
	UnwrittenChanges.Reset();
}

#endif
