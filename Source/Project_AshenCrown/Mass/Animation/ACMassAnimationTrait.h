#pragma once

#include "CoreMinimal.h"
#include "MassEntityTraitBase.h"
#include "MassEntityTypes.h"
#include "ACMassAnimationTrait.generated.h"

/** 근거리 VAT와 원거리 아틀라스가 공유하는 동작 인덱스(0~3)와 자동 선택 모드 */
UENUM(BlueprintType)
enum class EACMassMotion : uint8
{
	Idle,
	Walk,
	Jog,
	Attack,
	BySpeed,
	Showcase
};

USTRUCT()
struct FACMassAnimationParameters : public FMassConstSharedFragment
{
	GENERATED_BODY()

	/** 고정 동작, 이동 속도에 따른 BySpeed, 제자리 동작 비교용 Showcase 중 선택 */
	UPROPERTY(EditAnywhere, Category = "Animation")
	EACMassMotion Mode = EACMassMotion::BySpeed;

	/** 대기에서 걷기로 전환하는 수평 속도 기준 */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.1", Units = "cm/s"))
	float WalkSpeed = 10.f;

	/** 달리기 진입 속도 기준 */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.1", Units = "cm/s"))
	float JogSpeed = 260.f;

	/** 한 프레임의 수평 변위를 순간 이동으로 분류하는 거리 기준 */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "1", Units = "cm"))
	float TeleportDistance = 600.f;

	/** 이동 속도와 독립적으로 반복 동작과 공격에 적용하는 재생 배율 */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.05", ClampMax = "5"))
	float PlayRate = 1.f;

	/** 변환 시 기록한 대기·걷기·달리기·공격 순서의 원본 클립 길이(초) */
	UPROPERTY(EditAnywhere, Category = "Animation")
	FVector4 DurationSeconds = FVector4(227. / 30., 1.5, 53. / 30., 1.);
};

/** 서버의 이동 판정과 전투 로직이 기록하고 클라이언트가 수신하는 동작 요청 */
USTRUCT()
struct FACMassAnimationRequestFragment : public FMassFragment
{
	GENERATED_BODY()

	/** 서버 월드의 GetTimeSeconds() 기준으로 공격 시작 시각 갱신, 재호출 시 처음부터 재생 */
	void PlayAttack(double ServerWorldSeconds)
	{
		AttackStartSeconds = FMath::Max(UE_SMALL_NUMBER, float(ServerWorldSeconds));
	}

	/** 피격 등으로 진행 중인 공격 표시를 중단할 때 시작 시각 초기화 */
	void CancelAttack() { AttackStartSeconds = 0.f; }

	/** 위치 패킷의 수신 간격에 따른 오판을 방지하기 위해 서버에서 판정한 이동 동작 */
	EACMassMotion Locomotion = EACMassMotion::Idle;
	/** 마지막 공격의 서버 시작 시각(초), 요청 전이나 취소 시 0으로 초기화 */
	float AttackStartSeconds = 0.f;
};

/** 서버와 독립 실행 월드에서 수평 속도를 추정하기 위한 직전 위치와 정지 시간 */
USTRUCT()
struct FACMassLocomotionSampleFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector2D LastLocation = FVector2D::ZeroVector;
	float FilteredSpeed = 0.f;
	float StationarySeconds = 0.f;
	bool bInitialized = false;
};

/** 리슨 호스트·원격 클라이언트·독립 실행 월드에서만 유지하는 현재 동작과 재생 비율 */
USTRUCT()
struct FACMassAnimationFragment : public FMassFragment
{
	GENERATED_BODY()

	float Phase = 0.f;
	EACMassMotion Clip = EACMassMotion::Idle;
};

/** 월드의 네트워크 역할에 맞춰 이동 판정과 화면 재생 데이터를 구성하는 애니메이션 Trait */
UCLASS(meta = (DisplayName = "AC Mass Animation"))
class PROJECT_ASHENCROWN_API UACMassAnimationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Animation")
	FACMassAnimationParameters Settings;

	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
