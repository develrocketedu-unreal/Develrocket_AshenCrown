#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AI/ACUnitPawn.h"
#include "ACProjectile.generated.h"

class USphereComponent;
class UProjectileMovementComponent;

class AACProjectile;

// 발사 측에서 받을 서버 명중 정보
DECLARE_DYNAMIC_DELEGATE_FourParams(FACProjectileImpact,
	APawn*, Shooter, APawn*, Target, AACProjectile*, Projectile, FVector, Point);

UCLASS(Blueprintable)
class PROJECT_ASHENCROWN_API AACProjectile : public AActor
{
	GENERATED_BODY()

public:
	AACProjectile();

	// 일반 피해 또는 외부 명중 처리 중 하나만 선택
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "AC|Combat",
		meta = (DisplayName = "Fire AC Projectile"))
	static AACProjectile* Fire(TSubclassOf<AACProjectile> ProjectileClass,
		APawn* Shooter, FVector Origin, FVector Direction,
		float Speed, float GravityScale, float Damage, const FACProjectileImpact& OnImpact);

protected:
	// 직격은 대상 한 명, 벽 충돌은 DirectTarget이 nullptr
	virtual void ResolveImpact(APawn* DirectTarget, const FVector& Point);

	// 직격과 범위 공격에서 공유할 대상 판정 및 피해 전달
	bool CanDamage(APawn* Target) const;
	void ApplyToTarget(APawn* Target, const FVector& Point);

private:
	UPROPERTY()
	TObjectPtr<USphereComponent> Sphere;

	UPROPERTY()
	TObjectPtr<UProjectileMovementComponent> Movement;

	// 발사 시 확정한 진영과 탄별 피해 정보
	EACUnitFaction Team = EACUnitFaction::Ally;
	float BaseDamage = 0.f;

	UPROPERTY()
	FACProjectileImpact ImpactCallback;

	// 중복 충돌과 수명 만료의 경합 방지
	bool bFinished = false;

	UFUNCTION()
	void OnPawnOverlap(UPrimitiveComponent* Component, AActor* Other,
		UPrimitiveComponent* OtherComp, int32 BodyIndex, bool bSweep, const FHitResult& Hit);

	UFUNCTION()
	void OnBlocked(const FHitResult& Hit);

	virtual void LifeSpanExpired() override;
	void Finish();
};