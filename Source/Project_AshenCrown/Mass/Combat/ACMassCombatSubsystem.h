#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "ACMassCombatSubsystem.generated.h"

struct FMassEntityManager;

UENUM(BlueprintType)
enum class EACMassHealthEffect : uint8
{
	Damage,
	Heal
};

/** 권한 월드에서만 체력을 변경한다. 요청은 게임 스레드에서 접수하고 Mass 처리 밖에서 접수 순서대로 판정한다. */
UCLASS(BlueprintType, Config=Mass)
class PROJECT_ASHENCROWN_API UACMassCombatSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 반환값은 접수 성공 여부. 실제 적용 시 핸들의 세대와 생존 여부를 다시 확인한다. */
	bool QueueEffect(FMassEntityHandle Target, EACMassHealthEffect Effect, float Amount);

	/** 복제 ID가 있는 단일 대상. 클라이언트에서 서버로 전달하는 RPC가 아니다. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Mass|Combat")
	bool QueueEffectByNetworkID(int64 TargetNetworkID, EACMassHealthEffect Effect, float Amount);

	/** 수평 원과 개체 충돌 반경이 겹치고 중심 높이 차이가 HalfHeightCm 이하인 생존 대상에 한 번씩 적용 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Mass|Combat")
	bool QueueAreaEffect(FVector Center, float RadiusCm, float HalfHeightCm, EACMassHealthEffect Effect, float Amount,
		int64 IgnoreNetworkID = 0);

	/** 엔티티 제거 전 사망이 확정된 시점에 한 번 발생. 복제 ID가 없으면 0 */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDeath, FMassEntityHandle, uint32);
	FOnDeath OnDeath;

	bool IsAwaitingDespawn(uint32 NetworkID) const { return DyingIDs.Contains(NetworkID); }

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

private:
	struct FRequest
	{
		EACMassHealthEffect Effect;
		float Amount;
		FMassEntityHandle Target;
		uint32 NetworkID = 0;
		FVector Center = FVector::ZeroVector;
		float Radius = 0.f;
		float HalfHeight = 0.f;
	};

	struct FRemoval
	{
		FMassEntityHandle Target;
		double RemoveAt;
		uint32 NetworkID;
		bool operator<(const FRemoval& Other) const { return RemoveAt < Other.RemoveAt; }
	};

	bool CanQueue(EACMassHealthEffect Effect, float Amount) const;
	void Apply(FMassEntityManager& Manager, FMassEntityHandle Target, const FRequest& Request, double Now);
	void DespawnExpired(FMassEntityManager& Manager, double Now);

	/** 사망 클립이 길면 재생이 끝날 때까지 유지 */
	UPROPERTY(Config)
	float DespawnDelaySeconds = 2.f;

	/** 마지막 포즈가 전송되기 전에 제거되는 상황을 줄이기 위한 여유 시간 */
	UPROPERTY(Config)
	float DeathHoldSeconds = 0.35f;

	/** 스포너별 등록 해제와 네트워크 제거가 한 프레임에 몰리지 않도록 제한 */
	UPROPERTY(Config)
	int32 MaxDespawnsPerTick = 128;

	TArray<FRequest> Pending;
	TArray<FRemoval> Removals;
	TSet<uint32> DyingIDs;
	bool bDraining = false;
};
