#pragma once

#include "CoreMinimal.h"
#include "MassEntityTraitBase.h"
#include "MassEntityTypes.h"
#include "ACMassAnimationTrait.generated.h"

/** 기존 에셋과 호환되는 기본 동작과 자동 선택 모드. 실제 클립 인덱스와 분리 */
UENUM(BlueprintType)
enum class EACMassMotion : uint8
{
	Idle,
	Walk,
	Jog,
	Attack,
	BySpeed,
	Showcase,
	Named
};

/** 명시적으로 요청한 동작의 종료 처리 */
UENUM(BlueprintType)
enum class EACMassClipEnd : uint8
{
	Once,
	Loop,
	Hold
};

/** 베이크 결과에서 읽은 재생 정보. 텍스처와 동일한 순서로 설정에 한 번만 저장 */
USTRUCT(BlueprintType)
struct FACMassClip
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Animation")
	FName Key;

	UPROPERTY(VisibleAnywhere, Category = "Animation")
	float Seconds = 0.f;

	UPROPERTY(VisibleAnywhere, Category = "Animation")
	EACMassClipEnd End = EACMassClipEnd::Once;
};

USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassAnimationParameters : public FMassConstSharedFragment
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

	/** Named 모드에서 미리 볼 베이크 키 */
	UPROPERTY(EditAnywhere, Category = "Animation", meta = (EditCondition = "Mode == EACMassMotion::Named", EditConditionHides))
	FName PreviewKey;

	/** 빈 목록은 기존 4종 베이크의 직렬화 형식. 새 베이크의 순서와 길이는 에디터에서 읽기 전용 */
	UPROPERTY(VisibleAnywhere, Category = "Animation")
	TArray<FACMassClip> Clips;

	int32 NumClips() const { return Clips.IsEmpty() ? 4 : FMath::Min(Clips.Num(), int32(MAX_uint8)); }
	int32 FindClip(FName Key) const;
	FName GetKey(int32 Index) const;
	EACMassClipEnd GetEnd(int32 Index) const;
	double GetDuration(int32 Index) const;

	/** 기존 Manny 설정의 직렬화 필드 유지 */
	UPROPERTY()
	FVector4 DurationSeconds = FVector4(227. / 30., 1.5, 53. / 30., 1.);
};

/** 서버의 이동 판정과 전투 로직이 기록하고 클라이언트가 수신하는 동작 요청 */
USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassAnimationRequestFragment : public FMassFragment
{
	GENERATED_BODY()

	/** 255는 기존 PlayAttack을 위해 각 설정의 Attack 키를 조회하는 예약 값 */
	static constexpr uint8 DefaultAttack = MAX_uint8;

	/** 실제 공격·피격 진입 시 서버에서 한 번 호출. 알 수 없는 키는 이전 요청을 유지하고 실패 반환 */
	bool PlayClip(const FACMassAnimationParameters& Settings, FName Key, double ServerWorldSeconds);

	/** 기존 호출 규약 유지. 시작 시각 0은 취소 상태이므로 첫 프레임에 작은 양수 사용 */
	void PlayAttack(double ServerWorldSeconds)
	{
		if (bDead) return;
		ActionClip = DefaultAttack;
		ActionStartSeconds = FMath::Max(UE_SMALL_NUMBER, float(ServerWorldSeconds));
	}

	void CancelClip()
	{
		if (bDead) return;
		ActionStartSeconds = 0.f;
		ActionClip = DefaultAttack;
	}
	/** 늦게 도착한 기존 공격 취소로 후속 피격·사망 요청이 지워지는 상황 방지 */
	void CancelAttack()
	{
		if (ActionClip == DefaultAttack)
		{
			CancelClip();
		}
	}

	/** 서버가 판정한 이동 상태와 현재 동작의 베이크 인덱스 및 시작 시각(초) */
	EACMassMotion Locomotion = EACMassMotion::Idle;
	uint8 ActionClip = DefaultAttack;
	/** 서버와 수신 월드 모두 사망 후 도착한 공격·취소 요청을 무시 */
	bool bDead = false;
	float ActionStartSeconds = 0.f;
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
	uint8 Clip = 0;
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
