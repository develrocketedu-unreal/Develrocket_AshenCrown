#pragma once

#include "ACMassReplicationBudget.h"
#include "ACMassReplicationTypes.h"
#include "MassClientBubbleInfoBase.h"
#include "MassClientBubbleSerializerBase.h"
#include "ACMassClientBubble.generated.h"

/** 한 연결의 Fast Array 변경을 해당 월드의 Mass 엔티티에 반영하는 핸들러 */
class FACMassClientBubbleHandler final : public TClientBubbleHandlerBase<FACMassAgentItem>
{
public:
	using FTransformHandler = TMassClientBubbleTransformHandler<FACMassAgentItem>;
	FTransformHandler Transforms{*this};

#if UE_REPLICATION_COMPILE_SERVER_CODE
	// 공유 Replicator와 분리해 연결별 목록과 수명을 맞춘 복제 한도 관리 객체
	FACMassReplicationBudget Budget;
	void PlanReplication(const FACMassReplicationLimits& Limits) { Budget.Plan(Limits, NetworkIDToAgentHandleMap); }
#endif

#if !UE_BUILD_SHIPPING
	// 서버 전용 GetAgents()를 사용할 수 없는 클라이언트 빌드용 읽기 전용 목록
	TConstArrayView<FACMassAgentItem> GetDebugAgents() const { return *Agents; }
	int32 GetDebugClientIndex() const { return ClientHandle.IsValid() ? ClientHandle.GetIndex() : INDEX_NONE; }
#endif

private:
#if UE_REPLICATION_COMPILE_CLIENT_CODE
#if !UE_BUILD_SHIPPING
	virtual void PreReplicatedRemove(TArrayView<int32> RemovedIndices, int32 FinalSize) override;
	void TraceReceived(const TCHAR* Event, TConstArrayView<int32> Indices) const;
#endif
	virtual void PostReplicatedAdd(TArrayView<int32> AddedIndices, int32 FinalSize) override;
	virtual void PostReplicatedChange(TArrayView<int32> ChangedIndices, int32 FinalSize) override;
	static void ApplyChange(const FMassEntityView& Entity, const FACMassReplicatedAgent& Agent);
#endif
};

/** 연결별 Fast Array의 추가·변경·제거를 직렬화하고 핸들러와 배열을 함께 관리하는 구조체 */
USTRUCT()
struct FACMassClientBubbleSerializer : public FMassClientBubbleSerializerBase
{
	GENERATED_BODY()

	FACMassClientBubbleSerializer()
	{
		Handler.Initialize(Agents, *this);
	}

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Params);
	uint32 MembershipSignature() const;

#if !UE_BUILD_SHIPPING
	// 채널 헤더와 재전송 비용을 제외한 Fast Array 직렬화 통계
	int64 WrittenBits = 0;
	int64 PeakDeltaBits = 0;
	int32 WrittenDeltas = 0;
#endif

	FACMassClientBubbleHandler Handler;

private:
	UPROPERTY(Transient)
	TArray<FACMassAgentItem> Agents;
};

template<>
struct TStructOpsTypeTraits<FACMassClientBubbleSerializer> : TStructOpsTypeTraitsBase2<FACMassClientBubbleSerializer>
{
	// 복사된 핸들러가 원본 배열을 참조하는 문제를 막기 위해 값 복사 금지
	enum { WithNetDeltaSerializer = true, WithCopy = false };
};

/** 원격 접속자별로 생성해 소유자에게만 동기화하는 복제 목록 */
UCLASS(Config = Mass)
class AACMassClientBubbleInfo : public AMassClientBubbleInfoBase
{
	GENERATED_BODY()

public:
	explicit AACMassClientBubbleInfo(const FObjectInitializer& ObjectInitializer);
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	FACMassClientBubbleHandler& GetHandler() { return State.Handler; }
	const FACMassReplicationLimits& GetLimits() const { return Limits; }

	virtual void PostInitProperties() override;
	virtual void PostNetReceive() override;
	virtual void PreReplication(IRepChangedPropertyTracker& ChangedPropertyTracker) override;

#if !UE_BUILD_SHIPPING
	const FACMassClientBubbleSerializer& GetDebugState() const { return State; }
#endif

private:
	// 인스턴스 초기화 시 안전한 범위로 제한할 서버 설정
	UPROPERTY(Config)
	int32 MaxAgentsPerConnection = 1000;

	UPROPERTY(Config)
	int32 MaxAddsPerUpdate = 96;

	// 실제 변경 여부와 무관하게 갱신 한 번에 검사할 수 있는 기존 항목 수
	UPROPERTY(Config)
	int32 MaxPoseChecksPerUpdate = 288;

	UPROPERTY(Config)
	float CombatRadiusCm = 1000.f;

	// 근접 전투 반경에 들어오기 전에 복제 후보로 포함할 추가 거리(cm)
	UPROPERTY(Config)
	float RetentionDistanceCm = 150.f;

	// 경계에서 기존 일반 개체의 잦은 교체를 줄이기 위한 거리 여유(cm)
	UPROPERTY(Config)
	float CombatLeadCm = 250.f;

	FACMassReplicationLimits Limits;

	// 상위 32비트에 누적 삭제 수, 하위 32비트에 순서와 무관한 목록 대조 값 저장
	UPROPERTY(Replicated)
	uint64 RemovalCheckpoint = 0;

	uint32 LastConfirmed = 0;

	// 개체별 RPC 호출을 피하기 위한 연결 단위 삭제 확인 응답
	UFUNCTION(Server, Reliable)
	void ServerConfirmRemovals(uint32 Through);

	UPROPERTY(Replicated, Transient)
	FACMassClientBubbleSerializer State;
};
