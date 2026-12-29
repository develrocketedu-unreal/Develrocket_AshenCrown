#pragma once

#include "CoreMinimal.h"
#include "MassReplicationTypes.h"

// 한 접속자의 모든 스포너와 엔티티 타입이 공유하는 복제 한도
struct FACMassReplicationLimits
{
	// 현재 복제 형식으로 검증한 연결별 최대 목록 길이
	static constexpr int32 MaxTestedAgents = 1000;

	int32 Capacity = MaxTestedAgents;
	int32 AddsPerUpdate = 96;
	int32 PoseChecksPerUpdate = 288;
	float CombatRadiusCm = 1000.f;
	float RetentionCm = 150.f;
	float CombatLeadCm = 250.f;
};

#if UE_REPLICATION_COMPILE_SERVER_CODE

/**
 * 한 연결의 모든 청크에서 후보를 모아 다음 복제 갱신에 포함할 ID 선정
 * 청크 뷰 보관 없이 전송 시점에 Mass에서 최신 좌표 조회
 */
class FACMassReplicationBudget
{
public:
	void BeginGather(uint64 Frame);
	void Observe(uint32 ID, float DistanceSq, bool bCombat, bool bImportant, double NextCheck);
	void Plan(const FACMassReplicationLimits& Limits, const TMap<FMassNetworkID, FMassReplicatedAgentHandle>& Live);

	bool IsSelected(uint32 ID) const { return Grants.Contains(ID); }
	bool TryAdmit(uint32 ID, int32 CurrentCount, int32 Capacity);
	bool TryCheckPose(uint32 ID);
	void NoteChanged(uint32 ID);
	void Forget(uint32 ID, bool bRemoved);
	// 삭제보다 신규 등록이 먼저 도착할 경우를 대비해 응답 전까지 재사용을 보류한 자리 수
	int32 HeldSlots() const { return static_cast<int32>(Retired - Confirmed); }
	uint32 GetRetired() const { return Retired; }
	void ConfirmRemovals(uint32 Through);
	void ResetEmpty();
	void OnDeltaWritten();

#if !UE_BUILD_SHIPPING
	/** 마지막 계획의 후보 분포와 연결 유지 기간 중 기록한 최대 사용량 */
	struct FStats
	{
		int32 Candidates = 0;
		int32 Combat = 0;
		int32 Important = 0;
		int32 Selected = 0;
		int32 Waiting = 0;
		int32 PeakAdds = 0;
		int32 PeakChecks = 0;
		int32 PeakChanged = 0;
		int32 PeakOverflow = 0;
	};
	const FStats& GetStats() const { return Stats; }
#endif

private:
	// 유지·신규 진입·위치 검사 중 각 ID에 허용된 처리 구분
	enum class EGrant : uint8 { Keep, Admit, CheckPose };
	struct FCandidate
	{
		uint32 ID;
		float DistanceSq;
		double NextCheck;
		bool bCombat;
		bool bImportant;
		bool bPresent = false;
	};

	uint64 GatherFrame = MAX_uint64;
	TArray<FCandidate> Candidates;
	TArray<FCandidate> Due;
	TMap<uint32, EGrant> Grants;
	bool bHasBatch = false;
	int32 ChangeLimit = 0;
	uint32 Retired = 0;
	uint32 Confirmed = 0;
	// PreReplication 호출 횟수와 무관하게 실제 직렬화까지 누적하는 전송 대기 목록
	TSet<uint32> UnwrittenAdds;
	TSet<uint32> UnwrittenChanges;

#if !UE_BUILD_SHIPPING
	FStats Stats;
	int32 Checks = 0;
#endif
};

#endif
