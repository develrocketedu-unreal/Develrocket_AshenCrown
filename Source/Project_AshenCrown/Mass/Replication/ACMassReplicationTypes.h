#pragma once

#include "Engine/NetSerialization.h"
#include "MassReplicationTransformHandlers.h"
#include "ACMassReplicationTypes.generated.h"

/** 위치와 수평 회전만 전송한다. 필드 순서나 정밀도를 바꾸면 양쪽 빌드와 초기 목록 크기를 함께 확인한다. */
USTRUCT()
struct FACMassNetPose : public FReplicatedAgentPositionYawData
{
	GENERATED_BODY()

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
	{
		// 위치는 0.1cm 단위다. Mass의 Yaw는 라디안이고 회전 압축 함수는 도 단위를 받는다.
		FVector_NetQuantize10 Location(GetPosition());
		Location.NetSerialize(Ar, Map, bOutSuccess);
		uint16 Heading = FRotator::CompressAxisToShort(FMath::RadiansToDegrees(GetYaw()));
		Ar << Heading;
		bOutSuccess &= !Ar.IsError();
		// 읽기를 끝낸 뒤에만 반영한다. 전송 실패 여부는 bOutSuccess로 호출자에게 전달한다.
		if (Ar.IsLoading() && bOutSuccess)
		{
			SetPosition(Location);
			SetYaw(static_cast<float>(FMath::DegreesToRadians(FRotator::DecompressAxisFromShort(Heading))));
		}
		return true;
	}
};

template<>
struct TStructOpsTypeTraits<FACMassNetPose> : TStructOpsTypeTraitsBase2<FACMassNetPose>
{
	enum { WithNetSerializer = true, WithNetSharedSerialization = true };
};

/** 기본 구조체의 NetworkID는 개체를, TemplateID는 생성 구성을 식별한다. 경로와 AI 상태는 서버에서 관리한다. */
USTRUCT()
struct FACMassReplicatedAgent : public FReplicatedAgentBase
{
	GENERATED_BODY()

	const FReplicatedAgentPositionYawData& GetPositionYaw() const { return PositionYaw; }
	FReplicatedAgentPositionYawData& GetReplicatedPositionYawDataMutable() { return PositionYaw; }

private:
	UPROPERTY(Transient)
	FACMassNetPose PositionYaw;
};

/** 연결별 Fast Array의 항목 하나. 배열 인덱스는 바뀔 수 있으므로 기기 간 식별자로 쓰지 않는다. */
USTRUCT()
struct FACMassAgentItem : public FMassFastArrayItemBase
{
	GENERATED_BODY()

	using FReplicatedAgentType = FACMassReplicatedAgent;

	FACMassAgentItem() = default;
	FACMassAgentItem(const FACMassReplicatedAgent& InAgent, FMassReplicatedAgentHandle InHandle)
		: FMassFastArrayItemBase(InHandle), Agent(InAgent)
	{
	}

	UPROPERTY()
	FACMassReplicatedAgent Agent;
};
