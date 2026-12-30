#pragma once

#include "ACMassSignals.h"
#include "GameFramework/Info.h"
#include "ACMassWarningChannel.generated.h"

/** 접속자 한 명의 활성 공격 예고만 유지하는 별도 액터 채널 */
UCLASS(NotPlaceable, Transient)
class AACMassWarningChannel : public AInfo
{
	GENERATED_BODY()

public:
	AACMassWarningChannel();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	void Publish(const TArray<FACMassAttackWarning>& Active);
	const TArray<FACMassAttackWarning>& GetSnapshot() const { return Snapshot; }

private:
	// 이벤트 유실이나 중도 접속 후에도 남은 예고를 복원하기 위한 활성 상태 복제
	UPROPERTY(ReplicatedUsing=OnRep_Snapshot)
	TArray<FACMassAttackWarning> Snapshot;

	UPROPERTY(Replicated)
	uint32 AuditRevision = 0;

	UFUNCTION()
	void OnRep_Snapshot();

	// 전투 판정에 사용하지 않는 개발용 연결별 수신 확인
	UFUNCTION(Server, Reliable)
	void ServerConfirmWarnings(uint32 Revision, double ReceiptSeconds);

#if !UE_BUILD_SHIPPING
	uint32 RevisionCounter = 0;
	TMap<uint32, TArray<int32>> SentIDs;
	TSet<int32> ConfirmedIDs;
#endif
};
