#pragma once

#include "Engine/NetSerialization.h"
#include "MassEntityTypes.h"
#include "MassReplicationTransformHandlers.h"
#include "ACMassReplicationTypes.generated.h"

/** 접속자의 후보가 모두 고정 대열이고 상한 이내인 경우에만 전체 표시 허용 */
USTRUCT()
struct FACMassFixedRosterTag : public FMassTag
{
	GENERATED_BODY()
};

/** 같은 전투 우선순위 안에서 보스 등을 일반 병사보다 먼저 복제하기 위한 선택 태그 */
USTRUCT()
struct FACMassReplicationPriorityTag : public FMassTag
{
	GENERATED_BODY()
};

/** 위치와 수평 회전의 압축 전송 형식으로, 서버와 클라이언트 간 필드 순서와 정밀도 일치 필요 */
USTRUCT()
struct FACMassNetPose : public FReplicatedAgentPositionYawData
{
	GENERATED_BODY()

	bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
	{
		// 위치의 0.1cm 단위 양자화와 Yaw 압축을 위한 라디안·도 단위 변환
		FVector_NetQuantize10 Location(GetPosition());
		Location.NetSerialize(Ar, Map, bOutSuccess);
		uint16 Heading = FRotator::CompressAxisToShort(FMath::RadiansToDegrees(GetYaw()));
		Ar << Heading;
		bOutSuccess &= !Ar.IsError();
		// 역직렬화 성공 시에만 위치와 회전 반영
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

/** NetworkID로 개체를 구분하고 TemplateID로 생성 구성을 찾는 복제 데이터 */
USTRUCT()
struct FACMassReplicatedAgent : public FReplicatedAgentBase
{
	GENERATED_BODY()

	const FReplicatedAgentPositionYawData& GetPositionYaw() const { return PositionYaw; }
	FReplicatedAgentPositionYawData& GetReplicatedPositionYawDataMutable() { return PositionYaw; }

	/** 수신 위치로 속도를 역산하지 않도록 서버에서 확정한 이동 동작 */
	UPROPERTY(Transient)
	uint8 Locomotion = 0;

	/** 템플릿과 동일한 순서의 동작 번호. 이름 문자열 대신 연결당 1바이트로 전달 */
	UPROPERTY(Transient)
	uint8 ActionClip = MAX_uint8;

	/** Stat Trait이 있는 대상만 사용. 0은 사망, 1~255는 생존 체력 비율 */
	UPROPERTY(Transient)
	uint8 HealthByte = MAX_uint8;

	/** 서버에서 동작을 시작한 시각(초). 요청 전 및 취소 시 0 */
	UPROPERTY(Transient)
	float ActionStartSeconds = 0.f;

private:
	UPROPERTY(Transient)
	FACMassNetPose PositionYaw;
};

/** 재정렬 가능한 배열 인덱스와 별개로 개체를 식별하는 연결별 Fast Array 항목 */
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
