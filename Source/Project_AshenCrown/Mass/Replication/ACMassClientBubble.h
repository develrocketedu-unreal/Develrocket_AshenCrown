#pragma once

#include "ACMassReplicationTypes.h"
#include "MassClientBubbleInfoBase.h"
#include "MassClientBubbleSerializerBase.h"
#include "ACMassClientBubble.generated.h"

/** 한 연결에서 받은 Fast Array 변경을 해당 월드의 Mass 엔티티에 반영한다. */
class FACMassClientBubbleHandler final : public TClientBubbleHandlerBase<FACMassAgentItem>
{
public:
	using FTransformHandler = TMassClientBubbleTransformHandler<FACMassAgentItem>;
	FTransformHandler Transforms{*this};

#if !UE_BUILD_SHIPPING
	// 클라이언트 전용 빌드에도 읽기 전용 뷰를 제공한다. 엔진의 GetAgents()는 서버 코드용이다.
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

/** 연결별 배열의 추가·변경·제거를 직렬화한다. Handler가 이 배열을 참조하므로 둘의 수명을 함께 관리한다. */
USTRUCT()
struct FACMassClientBubbleSerializer : public FMassClientBubbleSerializerBase
{
	GENERATED_BODY()

	FACMassClientBubbleSerializer()
	{
		Handler.Initialize(Agents, *this);
	}

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& Params)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FACMassAgentItem, FACMassClientBubbleSerializer>(
			Agents, Params, *this);
	}

	FACMassClientBubbleHandler Handler;

private:
	UPROPERTY(Transient)
	TArray<FACMassAgentItem> Agents;
};

template<>
struct TStructOpsTypeTraits<FACMassClientBubbleSerializer> : TStructOpsTypeTraitsBase2<FACMassClientBubbleSerializer>
{
	// 복사하면 Handler가 원본 배열을 가리킬 수 있으므로 값 복사를 막는다.
	enum { WithNetDeltaSerializer = true, WithCopy = false };
};

/** 원격 연결마다 소유자에게만 복제되는 목록을 둔다. 리슨 호스트는 서버 엔티티를 직접 표시한다. */
UCLASS()
class AACMassClientBubbleInfo : public AMassClientBubbleInfoBase
{
	GENERATED_BODY()

public:
	explicit AACMassClientBubbleInfo(const FObjectInitializer& ObjectInitializer);
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	FACMassClientBubbleHandler& GetHandler() { return State.Handler; }

private:
	UPROPERTY(Replicated, Transient)
	FACMassClientBubbleSerializer State;
};
