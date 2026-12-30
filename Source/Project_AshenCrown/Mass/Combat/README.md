# Mass 피격과 사망 연동

## 먼저 확인하기

UE 5.9에서 `/Game/Developers/dnj45/MassEffect_Combat`을 열고 독립 실행 또는 리슨 서버로 플레이한다. 예제는 9×9 대열 81명과 `DA_Mass_Combat_Animated`, `DT_EntityStats`의 `Manny` 행을 쓴다. 기존 테스트 맵의 설정은 유지한다.

서버 개발 콘솔에서 아래 명령을 한 줄씩 실행한다. 전체를 확인한 뒤 중앙 앞줄에 원형 피해를 주고, 피격 동작이 끝나면 치명타를 준다. 초기 체력은 100이고 방어력은 0이다.

```text
ac.Mass.Dump
ac.Mass.Combat area 480 0 0 275 100 25
ac.Mass.Combat area 480 0 0 275 100 999
ac.Mass.Dump
```

서버나 클라이언트의 `ac.Mass.Dump <NetworkID>`에서 `HealthByte`, `Dead`, `ActionIndex`, `ActionStart`, `Clip`, `Phase`를 확인한다. ID는 첫 조회 결과의 `ExampleID`를 사용한다. 단일 대상 예시는 `ac.Mass.Combat damage 1 40`, `ac.Mass.Combat heal 1 20`이다. ID가 없는 독립 실행 개체는 위치 또는 C++ 핸들로 지정한다. 개발 콘솔 명령은 Shipping에서 제외된다.

## 공격을 연결하는 방법

[Stat Trait 설정](../Replication/README.md)을 마친 뒤 게임 스레드에서 권한 월드의 `UACMassCombatSubsystem`을 얻는다. 블루프린트에서는 **Get AC Mass Combat Subsystem**으로 **Queue Effect by Network ID** 또는 **Queue Area Effect**를 호출한다. 서버가 공격의 유효성과 원 피해량을 정하고 타격 시점에 한 번 호출한다. 클라이언트가 보낸 요청은 처리하지 않는다.

```cpp
#include "Project_AshenCrown/Mass/Combat/ACMassCombatSubsystem.h"

if (auto* Combat = World->GetSubsystem<UACMassCombatSubsystem>())
{
    Combat->QueueEffect(TargetHandle, EACMassHealthEffect::Damage, 40.f);
    Combat->QueueEffectByNetworkID(OtherID, EACMassHealthEffect::Heal, 20.f);
    Combat->QueueAreaEffect(ImpactPoint, 275.f, 100.f, EACMassHealthEffect::Damage, 25.f, AttackerID);
}
```

세 호출은 각각 독립된 예시다. 반환값은 요청 접수 여부다. 유효한 대상인지, 이미 사망했는지는 Mass 처리와 명령 반영이 끝난 다음 안전한 틱에 접수 순서대로 확인한다. 같은 대상에 피해와 회복이 들어오면 각 요청 직후 체력을 0부터 최대 체력 사이로 제한한다. 피해는 `max(0, 원 피해량 - Defense)`를 적용한다. 완전 방어와 회복에는 피격 동작이 없다.

- 핸들은 한 월드 안에서만 사용한다. 단일 핸들만 요청한 틱에는 전체 엔티티를 순회하지 않는다. ID 조회와 범위 판정에 필요한 목록은 같은 틱의 요청들이 공유한다.
- 원형 판정은 400cm 수평 격자에 각 중심을 한 번씩 넣는다. 수평 거리 ≤ 공격 반경 + 개체별 `CollisionRadius`, 중심 높이 차이 ≤ `HalfHeightCm`인 대상을 포함한다. `IgnoreNetworkID`의 기본값 0은 제외 대상이 없다는 뜻이다. 진영 구분, 지형 가림, 플레이어 GAS 및 물리 충돌은 이 판정 범위에 포함되지 않는다.
- `FACMassHealthFragment`는 권한 월드의 실수 체력이다. 직접 쓰면 전투 상태와 동기화되지 않는다. 표시에는 `FACMassCombatFragment::GetHealthRatio()`를 쓴다. 0은 사망, 1~255는 생존이다. 네트워크는 현재 체력 비율과 동작 인덱스·시작 시각을 보낸다. 한 갱신 안의 여러 피격은 최종 상태로 합쳐질 수 있다.
- 이동·공격 AI는 `FACMassCombatFragment::IsDead()`를 검사해 사망 개체를 제외한다. 사망 시 해당 ID의 공격 예고가 취소되고 제거 대기 중인 발신자의 새 예고도 거부된다. `OnDeath`는 권한 월드에서 개체당 한 번 핸들과 네트워크 ID를 전달한다. 처치 보상과 공격자 판정은 호출 측에서 연결한다.
- 애니메이션 키는 `Hit`에 `Once`, `Death`에 `Hold`를 쓴다. 사망 직후 이전 공격과 이후의 재생·취소 요청을 차단한다. 사망 키가 없다면 정지 자세로 대기한다. 애니메이션이 없어도 사망·제거는 동작한다.
- `Config/DefaultMass.ini`에서 최소 유지 시간 2초, 클립 종료 후 유지 시간 0.35초, 틱당 제거 한도 128개를 조정할 수 있다. 제거 시각은 사망 시각에 `max(최소 유지 시간, 클립 길이 / 재생 속도 + 종료 후 유지 시간)`을 더한다. 제거가 몰리면 순차적으로 처리한다. 레벨 스포너가 보유한 엔티티는 해당 스포너에서 등록을 해제한다.

## 재현과 검증

에디터 자동화 필터 `AshenCrown.Mass`에서 전투와 기존 격자·스탯·복제 테스트를 실행한다. `Scripts/Test-MassCombat.ps1`은 로컬 루프백에서 서버 한 대와 순차 접속하는 두 클라이언트를 실행한다. `-EditorPath`에 UE 5.9의 `UnrealEditor-Cmd.exe` 절대 경로를 전달하고 `-Mode Dedicated`와 `-Mode Listen`을 각각 확인한다. 결과 로그는 `Saved/MassTest/Combat`에 남는다.

에셋은 UVCS로 공유한다. 생성본이 없을 때는 `DA_Mass_Manny_Stats`와 원본 마네킹 및 Sword_and_Shield 동작을 동기화한 다음 아래 세 스크립트를 순서대로 UE Python 커맨드릿에서 실행한다. 베이크는 [기존 애니메이션 생성 절차](../Replication/README.md)의 렌더링 옵션을 사용한다.

1. `Scripts/Build-MassCombatClips.py`가 맨손 대기 자세에 피격을 합성하고 동등한 기준 자세의 사망 클립을 30fps로 변환한다.
2. 다음 인자로 전투용 베이크를 만든다. 원본 및 기존 출력은 덮어쓰지 않는다.

```text
Scripts/Build-MassAnimation.py --name Combat --config /Game/Developers/dnj45/Mass/Config/DA_Mass_Manny_Stats --clips /Game/Developers/m00nhyunw00/Characters/Mannequins/Anims/Unarmed/MM_Idle /Game/Developers/m00nhyunw00/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd /Game/Developers/m00nhyunw00/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Fwd /Game/Developers/m00nhyunw00/Characters/Mannequins/Anims/Unarmed/Attack/MM_Attack_01 /Game/Developers/dnj45/Mass/Animated/MM_Mass_Unarmed_Hit /Game/Developers/dnj45/Mass/Animated/MM_Mass_Unarmed_Death --keys Idle Walk Jog Attack Hit Death --poses 6 14 18 12 8 28 --ends Loop Loop Loop Once Once Hold --diameter 350 --center-z 76
```

3. `Scripts/Build-MassCombatExample.py`가 전투용 설정을 읽어 독립된 테스트 맵을 저장한다.
