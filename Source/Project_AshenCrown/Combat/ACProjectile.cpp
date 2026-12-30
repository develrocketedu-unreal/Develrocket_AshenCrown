#include "Combat/ACProjectile.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UObject/ConstructorHelpers.h"

// 플레이어와 아군은 같은 진영. 미등록 Pawn은 판정 제외
static bool ReadShotTeam(APawn* Pawn, EACUnitFaction& OutTeam)
{
    if (!IsValid(Pawn))
    {
        return false;
    }
    AACUnitPawn* Unit = Cast<AACUnitPawn>(Pawn);
    if (Unit && !Unit->IsAlive())
    {
        return false;
    }
    if (Pawn->IsPlayerControlled())
    {
        OutTeam = EACUnitFaction::Ally;
        return true;
    }
    if (!Unit)
    {
        return false;
    }
    OutTeam = Unit->GetUnitFaction();
    return true;
}

AACProjectile::AACProjectile()
{
    bReplicates = true;
    SetReplicateMovement(true);

    // 벽은 차단, Pawn은 겹침 후 진영 판정
    Sphere = CreateDefaultSubobject<USphereComponent>(TEXT("Sphere"));
    SetRootComponent(Sphere);
    Sphere->InitSphereRadius(8.f);
    Sphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Sphere->SetCollisionObjectType(ECC_WorldDynamic);
    Sphere->SetCollisionResponseToAllChannels(ECR_Ignore);
    Sphere->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
    Sphere->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
    Sphere->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    Sphere->SetGenerateOverlapEvents(true);
    Sphere->SetCanEverAffectNavigation(false);
    Sphere->OnComponentBeginOverlap.AddDynamic(this, &AACProjectile::OnPawnOverlap);

    // 충돌과 분리한 지름 16cm의 표시용 구체
    auto* Visual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Visual"));
    Visual->SetupAttachment(Sphere);
    Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Visual->SetCanEverAffectNavigation(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Ball(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (Ball.Succeeded())
    {
        Visual->SetStaticMesh(Ball.Object);
    }
    Visual->SetRelativeScale3D(FVector(0.16));

    // 서버의 발사 초기화가 끝날 때까지 이동 보류
    Movement = CreateDefaultSubobject<UProjectileMovementComponent>(TEXT("Movement"));
    Movement->SetUpdatedComponent(Sphere);
    Movement->SetAutoActivate(false);
    Movement->Velocity = FVector::ZeroVector;
    Movement->bSweepCollision = true;
    Movement->bShouldBounce = false;
    Movement->OnProjectileStop.AddDynamic(this, &AACProjectile::OnBlocked);
}

AACProjectile* AACProjectile::Fire(TSubclassOf<AACProjectile> ProjectileClass,
    APawn* Shooter, FVector Origin, FVector Direction,
    float Speed, float GravityScale, float Damage, const FACProjectileImpact& OnImpact)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_Projectile_Fire);

    // 서버에서 한 가지 피해 방식만 허용
    EACUnitFaction Faction;
    if (!ProjectileClass || ProjectileClass->HasAnyClassFlags(CLASS_Abstract)
        || !ReadShotTeam(Shooter, Faction) || !Shooter->HasAuthority()
        || Shooter->GetNetMode() == NM_Client || Speed <= 0.f || Direction.IsNearlyZero()
        || (OnImpact.IsBound() ? Damage != 0.f : Damage <= 0.f))
    {
        return nullptr;
    }

    FActorSpawnParameters Params;
    Params.Owner = Shooter;
    Params.Instigator = Shooter;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Shot = Shooter->GetWorld()->SpawnActor<AACProjectile>(
        ProjectileClass.Get(), Origin, Direction.Rotation(), Params);
    if (!Shot)
    {
        return nullptr;
    }

    Shot->Team = Faction;
    Shot->BaseDamage = Damage;
    // 발사 직후 바로 겹칠 수 있으므로 충돌 활성화 전에 등록
    Shot->ImpactCallback = OnImpact;
    Shot->Sphere->IgnoreActorWhenMoving(Shooter, true);
    Shot->Movement->ProjectileGravityScale = GravityScale;
    Shot->Movement->Velocity = Direction.GetSafeNormal() * Speed;
    Shot->SetLifeSpan(2.f);
    UE_LOG(LogTemp, Display, TEXT("[AC Shot] Fire %s"), *Shooter->GetActorNameOrLabel());
    Shot->Sphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    if (Shot->bFinished)
    {
        return nullptr;
    }
    Shot->Movement->Activate(true);
    return Shot;
}

void AACProjectile::OnPawnOverlap(UPrimitiveComponent* Component, AActor* Other,
    UPrimitiveComponent* OtherComp, int32 BodyIndex, bool bSweep, const FHitResult& Hit)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_Projectile_Overlap);

    APawn* Target = Cast<APawn>(Other);
    if (bFinished || !CanDamage(Target))
    {
        return;
    }

    // 피격 중 다시 겹쳐도 한 발만 처리
    bFinished = true;
    ResolveImpact(Target, bSweep ? FVector(Hit.ImpactPoint) : GetActorLocation());
    Finish();
}

void AACProjectile::OnBlocked(const FHitResult& Hit)
{
    if (HasAuthority() && !bFinished)
    {
        bFinished = true;
        UE_LOG(LogTemp, Display, TEXT("[AC Shot] Blocked %s"), *GetNameSafe(Hit.GetActor()));
        ResolveImpact(nullptr, Hit.ImpactPoint);
        Finish();
    }
}

bool AACProjectile::CanDamage(APawn* Target) const
{
    EACUnitFaction OtherTeam;
    return HasAuthority() && Target != GetInstigator()
        && ReadShotTeam(Target, OtherTeam) && Team != OtherTeam;
}

void AACProjectile::ResolveImpact(APawn* DirectTarget, const FVector& Point)
{
    // 기본탄은 벽에 피해를 주지 않고 첫 적만 타격
    if (DirectTarget)
    {
        ApplyToTarget(DirectTarget, Point);
    }
}

void AACProjectile::ApplyToTarget(APawn* Target, const FVector& Point)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_Projectile_Impact);
    if (!CanDamage(Target))
    {
        return;
    }

    // 외부 처리 모드에서는 연결이 끊겨도 일반 피해로 대체하지 않음
    if (BaseDamage == 0.f)
    {
        APawn* Shooter = GetInstigator();
        if (!IsValid(Shooter) || !ImpactCallback.IsBound())
        {
            UE_LOG(LogTemp, Warning, TEXT("[AC Shot] Missing impact receiver"));
            return;
        }
        ImpactCallback.Execute(Shooter, Target, this, Point);
    }
    else
    {
        const float Accepted = UGameplayStatics::ApplyDamage(Target, BaseDamage,
            GetInstigatorController(), this, UDamageType::StaticClass());
        UE_LOG(LogTemp, Display, TEXT("[AC Shot] Hit %s Accepted=%.0f"), *Target->GetActorNameOrLabel(), Accepted);
    }
}

void AACProjectile::LifeSpanExpired()
{
    if (!bFinished)
    {
        UE_LOG(LogTemp, Display, TEXT("[AC Shot] Expired"));
        Finish();
    }
}

void AACProjectile::Finish()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(AC_Projectile_Finish);

    // 종료 경로 통합. 풀링 전환 시 이곳에서 반환
    bFinished = true;
    ImpactCallback.Unbind();
    SetLifeSpan(0.f);
    Sphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Movement->StopMovementImmediately();
    Movement->Deactivate();
    Destroy();
}