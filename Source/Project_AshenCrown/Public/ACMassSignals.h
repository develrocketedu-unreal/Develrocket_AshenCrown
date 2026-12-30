#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ACMassSignals.generated.h"

class AACMassClientBubbleInfo;
class AACMassWarningChannel;
class APlayerController;
class ULineBatchComponent;

/** 원형 공격의 서버 기준 예고 정보. 공격자의 렌더링·복제 여부와 독립적인 위치 및 판정 예정 시각 */
USTRUCT(BlueprintType)
struct PROJECT_ASHENCROWN_API FACMassAttackWarning
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Mass|Warning")
	int32 WarningID = 0;

	/** 공격자가 없는 환경 공격에는 0 사용 */
	UPROPERTY(BlueprintReadOnly, Category="Mass|Warning")
	int64 SourceNetworkID = 0;

	UPROPERTY(BlueprintReadOnly, Category="Mass|Warning")
	FVector Center = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Mass|Warning")
	float RadiusCm = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Mass|Warning")
	double StartServerSeconds = 0.;

	UPROPERTY(BlueprintReadOnly, Category="Mass|Warning")
	double ImpactServerSeconds = 0.;

	bool operator==(const FACMassAttackWarning& Other) const { return WarningID == Other.WarningID; }
};

/** 서버의 목적지별 요청과 클라이언트 수신 확인 상태 */
struct FACMassDestinationRequest
{
	int32 Ticket = 0;
	FVector Center = FVector::ZeroVector;
	float RadiusCm = 0.f;
	double Expires = 0.;
	int32 Available = 0;
	int32 Requested = 0;
	bool bReady = false;
};

/** 전투·이동 코드에서 호출할 서버 API와 클라이언트 표시 상태. AI 판단·순간이동·피해 판정은 호출자 담당 */
UCLASS(BlueprintType, Config=Mass)
class PROJECT_ASHENCROWN_API UACMassSignals : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 서버의 예정 시각으로 원형 예고 등록. Target 미지정 시 범위 주변과 목적지 주변 플레이어 대상. 실패 시 0 반환 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Mass|Warning")
	int32 PublishAttackWarning(FVector Center, float RadiusCm, double ImpactServerSeconds,
		int64 SourceNetworkID = 0, APlayerController* Target = nullptr);

	/** 이미 보낸 공격 예고의 취소 및 서버의 활성 목록에서 제거 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Mass|Warning")
	bool CancelAttackWarning(int32 WarningID);

	/** 사망한 시전자의 미발동 예고만 취소. 발신자가 없는 환경 예고(0)는 유지 */
	void CancelAttackWarningsFrom(uint32 SourceNetworkID);

	/** 기본 링과 같은 서버 시계를 사용하는 로컬 UI·이펙트용 목록 조회 */
	UFUNCTION(BlueprintPure, Category="Mass|Warning")
	const TArray<FACMassAttackWarning>& GetLocalWarnings() const { return LocalWarnings; }

	/** 플레이어별 단일 목적지 준비 요청. 재요청 시 이전 요청 교체, 실패 시 0 반환 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Mass|Destination")
	int32 PrepareDestination(APlayerController* Player, FVector Center, float RadiusCm = 1000.f, float TimeoutSeconds = 3.f);

	/** 요청 반경 내 전체 후보의 Mass 수신 완료 여부. 지형 준비 및 이동 허가와 별도인 정보 */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category="Mass|Destination")
	bool IsDestinationReady(APlayerController* Player, int32 Ticket) const;

	/** 유효한 요청의 반경 내 후보 수와 선택 수, 선택 목록 확인 여부 조회. 둘의 차이는 사전 동기화 상한 초과분 */
	UFUNCTION(BlueprintPure, BlueprintAuthorityOnly, Category="Mass|Destination")
	bool GetDestinationProgress(APlayerController* Player, int32 Ticket, int32& Available, int32& Requested, bool& bConfirmed) const;

	/** 현재 요청과 일치할 때만 사전 동기화 종료 */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Mass|Destination")
	bool CancelDestination(APlayerController* Player, int32 Ticket);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual void Deinitialize() override;

#if !UE_BUILD_SHIPPING
	FString GetDiagnostics() const;
	void TrackAgent(uint32 ID, bool bAdded);
#endif

private:
	friend class AACMassClientBubbleInfo;
	friend class AACMassWarningChannel;

	struct FServerWarning
	{
		FACMassAttackWarning Data;
		TWeakObjectPtr<APlayerController> Target;
		bool bTargeted = false;
	};

	// 연결별 활성 개수 제한과 별개인 서버 전체 대기 한도
	static constexpr int32 MaxPending = 512;
	static constexpr int32 MaxWarnings = 32;
	int32 NextID = 0;
	int32 AllocateID();
	bool IsAuthorityWorld() const;
	void Dispatch(double Now);
	void Receive(const TArray<FACMassAttackWarning>& Snapshot, AACMassWarningChannel* Channel);
	void DrawWarnings(double Now);
	void RefreshSources(APlayerController* Player, TSet<uint32>& Out) const;
	void ResetLocal();

	UPROPERTY(Config)
	float WarningMarginCm = 1500.f;

	UPROPERTY(Config)
	float MinimumWarningSeconds = 0.35f;

	UPROPERTY(Config)
	bool bDrawWarningRings = true;

	TMap<int32, FServerWarning> Pending;
	TMap<TWeakObjectPtr<APlayerController>, FACMassDestinationRequest> Destinations;
	TMap<TWeakObjectPtr<APlayerController>, TWeakObjectPtr<AACMassWarningChannel>> Channels;
	TWeakObjectPtr<AACMassWarningChannel> LocalChannel;
	TArray<FACMassAttackWarning> LocalWarnings;
	double NextDispatch = 0.;
	bool bDispatchDirty = false;

	UPROPERTY(Transient)
	TObjectPtr<ULineBatchComponent> Rings;

#if !UE_BUILD_SHIPPING
	// 접속자의 첫 예고 수신·공격자 수신·표현 선택·링 제출 시각 분리
	struct FObservation
	{
		bool bChecked = false;
		double Received = -1.;
		double Source = -1.;
		double Representation = -1.;
		double Submitted = -1.;
	};
	struct FRemoteArrival
	{
		double Received = -1.;
		double Represented = -1.;
	};
	TMap<uint32, FRemoteArrival> Arrivals;
	TSet<uint32> AwaitingRepresentation;
	void TrackRepresentations();
	TMap<int32, FObservation> Observations;
	int32 SentCount = 0;
	int32 ConfirmedCount = 0;
	int32 LateAckCount = 0;
	int32 UnconfirmedAtImpact = 0;
	int32 ReceivedCount = 0;
	int32 LateCount = 0;
	int32 ExpiredOnArrival = 0;
	int32 SourceMissing = 0;
	int32 SubmittedCount = 0;
	int32 LateSubmitted = 0;
	int32 PeakOverflow = 0;
	double MinLead = TNumericLimits<double>::Max();
	void ObserveWarnings(double Now, bool bSubmitted);
#endif
};
