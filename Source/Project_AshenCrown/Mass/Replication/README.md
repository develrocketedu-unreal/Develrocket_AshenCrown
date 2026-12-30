# Mass 엔티티 복제와 이동 연동

UE 5.9 · `/Game/Developers/dnj45/MassEffect_Test` · 기본 설정 `DA_Mass_Cube`

## 에디터에서 캐릭터와 임포스터 만들기

1. Git으로 소스를 받고 UVCS에서 원본 에셋을 동기화한 뒤 Win64 `Project_AshenCrownEditor`를 빌드한다. 에디터를 다시 열고 **도구(Tools) → Ashen Crown → Mass Entity Builder**를 선택한다.
2. 원본 변경을 저장하고 **베이크 유형**, **출력 이름**, **출력 폴더**를 지정한다. 도구가 별도 UE 프로세스에서 디스크의 원본을 읽으므로 열어 둔 맵은 유지된다. GPU와 엔진에 포함된 Python 및 AnimToTexture 플러그인이 필요하다.
3. 애니메이션은 기본 설정 `DA_Mass_Manny`처럼 근거리 메시와 원거리 평면의 LOD 구간이 이어져야 한다. 메시 LOD, WPO를 쓰지 않는 마스터 재질 하나, 이를 직접 상속한 섹션 순서별 재질 인스턴스를 지정한다. 정적 메시 모드는 `DA_Mass_Cube`처럼 원본 하나 또는 기존 AC 임포스터가 있는 설정을 복제한다.
4. 애니메이션은 **동작 목록**에서 키, 시퀀스, 원거리 포즈 수, 종료 방식을 지정한다. **시연용 자동 분배**를 켜면 모든 동작을 나눠 볼 수 있다. 기본값은 속도에 반응하는 `BySpeed`다.
5. **입력 검사**에서 에셋·스켈레톤·프레임·출력 충돌과 용량을 확인한 뒤 **베이크 및 설정 생성**을 누른다. 실루엣 잘림은 실제 캡처 중 검사한다. 이때 실패하면 촬영 지름을 늘리거나 중심 Z를 맞춘다. 작업 로그는 `Saved/MassBuilder/<작업 ID>/Bake.log`에 있다.
6. **결과 찾기**로 새 설정을 열어 Spawner의 **Entity Types**에 배정한다. 기본 폴더 기준 애니메이션 설정은 `/Game/Mass/Config/DA_Mass_<이름>_Animated`, 정적 설정은 `/Game/Mass/Baked/DA_Mass_<이름>_Static`이다. 생성 에셋과 변경한 스포너의 외부 액터를 UVCS로 함께 공유한다.

같은 입력의 이전 결과 재사용을 켜면 원본·참조 패키지, 옵션, 스크립트, 엔진 버전 및 생성 파일을 로컬 캐시와 비교한다. 일치하면 다시 굽지 않는다. 비교할 기록이 없거나 결과가 바뀌었다면 새 출력 이름을 사용한다. `Saved/MassBuilder`와 `Scripts/__pycache__`는 공유하지 않는다.

**PIE 실시간 통계**를 켜면 같은 에디터 프로세스의 플레이 월드별 엔티티, 연결별 전송 목록 합계, 보간, 렌더링 등록, 임포스터, 재생 종류와 오류 수를 1초마다 확인할 수 있다. 별도 프로세스는 각 창에서 `ac.Mass.Dump`를 실행한다. 임포스터는 전체 등록 수에 포함되며 실제로 화면에 그려진 개수와 차이가 있을 수 있다.

## 데이터 테이블로 기본 스탯 연결하기

1. 콘텐츠 브라우저에서 **데이터 테이블**을 만들고 행 구조체로 **AC Mass Stat Row**(`FACMassStatRow`)를 선택한다. 플레이어 GAS용 `FACCharacterStatRow`와는 별개다.
2. 행을 추가하고 값을 저장한다. 최대 체력은 1 이상, 나머지는 0 이상이다. `MoveSpeed`는 cm/s, `AttackSpeed`는 초당 공격 횟수, `AttackRange`와 `CollisionRadius`는 cm 단위다.
3. 사용할 Mass Entity Config의 **Traits**에 **AC Mass Stat**을 추가한다. **Stat Row → Data Table**에서 테이블을 고른 뒤 **Row Name**에서 행을 지정한다. **Validate Entity Config**로 확인한다. 테이블이나 행이 없거나 값이 잘못되면 검증에 실패하고 해당 Trait은 스탯과 체력을 등록하지 않는다.
4. 이 설정을 스포너의 **Entity Types**에 연결한다. 스탯만 변경할 때는 다시 베이크할 필요가 없다. 템플릿 생성 시 값을 복사하므로 플레이를 종료하고 다시 시작한다.

예제는 `/Game/Developers/dnj45/Mass/Config/DA_Mass_Manny_Stats`다. 기존 애니메이션 설정을 복제해 같은 폴더의 `DT_EntityStats`에서 `Manny` 행을 연결했다. 원본 설정과 맵은 그대로 유지했다.

| 행 | MaxHealth | AttackPower | Defense | MoveSpeed | AttackSpeed | AttackRange | CollisionRadius | ExpReward |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Manny | 100 | 10 | 0 | 350 | 1 | 150 | 40 | 0 |

- 프로세서에서는 `FACMassStatParameters::Stats`를 읽는다. 같은 기본값을 공유하고 서버·독립 실행 월드에서만 개별 `FACMassHealthFragment::Health`를 최대 체력으로 초기화한다.
- [피해·회복과 피격·사망 연동](../Combat/README.md)의 서버 API로 체력을 변경한다. 이동 및 공격 대상 선택에서는 `FACMassCombatFragment::IsDead()`가 참인 개체를 제외한다. 보상 지급은 사망 이벤트를 받는 게임 코드에서 결정한다.
- 서버의 `ac.Mass.Dump`에서 `HealthEntities`로 현재 체력 보유 수를 확인한다. `ac.Mass.Dump 1`처럼 유효한 NetworkID를 지정하면 `MaxHealth`, `HealthByte`, `Dead`가 표시된다. 정밀한 `Health`는 서버·독립 실행 월드에서만 표시된다. 원격 클라이언트는 최초 수신·변경·재진입에 같은 전투 상태를 적용한다.

## 이동 담당자가 연결할 지점

1. 이동 Processor는 `EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone`에서 실행한다. 리슨 호스트도 서버 경로를 사용한다. 이동 대상은 팀에서 정의한 이동용 Tag나 Fragment로 한정한다.
2. 서버에서 `FTransformFragment`의 월드 위치(cm)와 회전(Yaw)을 갱신한다. 엔진의 `UMassReplicationProcessor`가 PostPhysics에서 읽는다. 같은 프레임에 반영하려면 PrePhysics 등 더 이른 단계에서 쓰거나 실행 순서를 지정한다.
3. 원격 클라이언트의 `FTransformFragment`는 복제 수신기와 `UACMassInterpolationProcessor`가 관리한다. 처음 생성되거나 다시 진입할 때, 또는 현재 표시 위치와의 거리가 600cm를 넘을 때는 즉시 적용한다. 나머지는 PrePhysics에서 기본 0.1초 동안 위치와 최단 경로 회전을 보간한다. 클라이언트에서 같은 엔티티의 좌표를 별도로 쓰면 표시가 어긋난다.
4. `ac.Mass.InterpSeconds 0`으로 보간을 끄고 수신 좌표를 비교한다. 0~0.25초 사이에서 설정할 수 있고 기본값 복원은 `ac.Mass.InterpSeconds 0.1`이다. `ac.Mass.SnapDistance 600`은 보간을 생략할 거리(cm)다. 연속 갱신 시 현재 표시 위치에서 새 목표로 이동한다. 경로 예측은 수행하지 않는다.

개별 RPC, 이동 전용 베이스 클래스, 복제 함수 직접 호출은 필요 없다. 네트워크 ID는 생성된 엔티티의 수명 동안 사용한다. 슬롯 번호, ISM 인덱스, `FMassEntityHandle`은 기기 사이에서 같은 값이라는 보장이 없다. Standalone에서는 복제 Trait이 생략되므로 이동 쿼리에 네트워크 Fragment를 필수로 넣지 않는다.

## 엔티티 설정과 생명주기

- 기본 Spawner가 서버에서 Entity Config와 생성 위치를 결정한다. 클라이언트는 같은 설정 에셋으로 템플릿을 등록하고 수신한 TemplateID로 엔티티를 생성한다. 중도 접속자는 현재 관련 범위의 목록을 받는다.
- 다른 설정을 사용할 때는 `FTransformFragment`와 원하는 시각화 Trait을 준비하고, `DA_Mass_Cube`의 **Replication** Trait 설정을 복사한다. Bubble Info Class는 `ACMassClientBubbleInfo`, Replicator Class는 `ACMassReplicator`다. 서버와 클라이언트가 동일한 에셋을 로드할 수 있어야 한다. 레벨 Spawner의 **Entity Types**에서 교체한다.
- 서버에서 한 개체를 제거할 때는 Spawner가 관리하는 엔티티라면 `AMassSpawner::DespawnEntity`를 Mass 처리 밖의 게임 스레드에서 사용한다. 전체 초기화는 `DoDespawning`을 사용한다. Processor 실행 중에는 직접 파괴하지 않고 안전한 시점에 처리한다. 제거 Observer가 해당 클라이언트의 Fast Array와 이전 전송 상태를 정리한다.
- 복제 범위를 벗어나 클라이언트에서 제거된 개체는 서버에 남을 수 있다. 피해나 사망 판단은 서버 상태를 따른다.

## 월드 로딩과 시각화

- 테스트 맵의 `MassSpawner_Cube`는 World Partition의 **Is Spatially Loaded**를 꺼서 접속할 때부터 템플릿을 등록한다. 이 구성을 다른 맵에 옮길 때도 클라이언트가 첫 복제 데이터를 받기 전에 모든 대상 템플릿을 등록해야 한다. 스포너를 공간 스트리밍에 포함한다면 항상 로드되는 별도 등록 경로를 먼저 준비한다.
- `Config/DefaultMass.ini`는 프로젝트 공통 설정이다. `MassVisualizationLODProcessor`와 `MassVisualizationProcessor`에 `ExecutionFlags=7`을 사용해 원격 클라이언트에서도 표시 처리를 실행한다. 기본 큐브의 시각화 Trait은 전용 서버에서 렌더링 데이터를 만들지 않는다.
- `DA_Mass_Cube`의 **Movable Visualization**에서 기본·가시 거리의 Off 기준은 모두 100m이고, 시각화 LOD별 개수 설정은 High 50, Medium 100, Low 1,000이다. 서버에 5,000개가 있어도 위에서 한 번에 전부 보이지 않을 수 있다. 생성 수는 서버 `Replicated`, 전달 수는 연결별 `Items`와 원격 `Replicated`, 실제 화면은 시각화 LOD로 나눠서 확인한다.

## 원거리 임포스터

`DA_Mass_Cube`의 **Movable Visualization → Static Mesh Instance Desc → Meshes**에서 원본과 평면을 나눈다. 첫 항목은 원본, 두 번째는 `AC Mass Impostor ISM`이다. 원본의 `Max LOD Significance`와 평면의 `Min LOD Significance`를 같은 값으로 맞춘다. 기본값 `2.08`은 Low 구간의 경계값이다. 단위는 미터가 아니며, 가시성·밀도에 따라 실제 거리가 달라진다. 두 값 사이에 간격을 두면 개체가 사라지고 범위를 겹치면 중복 표시된다.

- 클라이언트와 리슨 호스트는 각자 카메라와 인스턴스 방향으로 32×16개 시점 중 하나를 고른다. 색상·마스크와 노멀을 미리 구워 둔다. 원거리 평면은 광선 추적, 반사 캡처, 간접광 차폐에서 제외한다. 이동, 판정, 복제 한도는 그대로다.
- `ac.Mass.Dump`의 `Event=ISM`에서 메시와 머티리얼별 `Instances`를 확인한다. `Event=ISMSummary`의 `LOD0Triangles`는 등록 수에 원본 LOD0 삼각형 수를 곱한 합이다. 화면 밖 인스턴스도 포함하므로 GPU가 실제 그린 수와 다르다. Mass가 이전 메시를 한 프레임 더 등록할 수 있으므로 카메라를 멈춘 후 확인한다.
- 원본 메시나 재질을 교체하면 다시 굽는다. 정적 메시의 색상과 노멀을 캡처하는 방식이라 애니메이션, 투명 재질, 발광 등은 별도 처리가 필요하다. 다른 설정은 원본 메시 하나를 가진 Movable Visualization과 고유한 출력 이름을 준비한다.

### 명령줄에서 정적 임포스터 다시 굽기

에디터 타깃을 빌드하고 에디터를 닫은 후 프로젝트 루트의 PowerShell에서 실행한다. `$editor`에는 설치된 UE 5.9의 `UnrealEditor-Cmd.exe` 경로를 지정한다. 기본 명령은 `/Game/Mass/Impostors`에 출력하고 대상 설정을 갱신한다. 원본을 보존하려면 새 이름과 `--clone`을 추가한다. 정적 모드의 `--reuse`는 `--clone`과 함께 사용한다. `Saved/MassImpostors`의 TGA는 생성 과정에서만 사용한다.

```powershell
$project = (Resolve-Path .\Project_AshenCrown.uproject).Path
$bake = (Resolve-Path .\Scripts\Build-MassImpostor.py).Path
& $editor $project -run=pythonscript "-script=$bake" -AllowCommandletRendering -RenderOffscreen -unattended -nosound -nop4
```

다른 설정은 위 명령의 스크립트 인수를 `"-script=$bake --config=/Game/Enemies/DA_Archer --name=Archer --cutover=2.08"`처럼 바꾼다. 출력 이름이 다른 설정과 충돌하면 생성기가 중단된다. 그래픽 장치가 필요하며 `-nullrhi`로는 캡처할 수 없다.

## 매니퀸 군중 애니메이션

`/Game/Developers/dnj45/MassEffect_Animated`를 열고 Play를 누른다. `MassSpawner_Animated`의
`DA_Mass_Manny_Animated`는 **AC Mass Animation → Settings → Mode**가 `Showcase`다.
5,000개가 제자리에서 대기, 걷기, 달리기, 공격을 나눠 재생한다. 실제 적에 적용할 때는 설정을 복제하고
`BySpeed`로 바꾼다. 정지한 적은 대기로 보인다. 고정 동작을 지정하면 해당 클립을 반복한다.

### 동작 키와 서버 요청

- 설정당 1~255개까지 인덱스를 지정할 수 있다. 실제 수용량은 VAT 정점 수·전체 프레임·원거리 포즈 예산에 따라 달라진다. 키는 영문으로 시작하는 영문·숫자·밑줄 63자 이내로, 대소문자 구분 없이 고유해야 한다. `None`은 예약어다.
- `BySpeed`는 `Idle`, `Walk`, `Jog` 키를 찾는다. Idle이 없으면 첫 클립을 사용한다. 보행과 달리기 중 하나만 있으면 둘 다 그 클립을 사용하고, 둘 다 없으면 대기로 복귀한다. `Named`와 `PreviewKey`로 한 동작만 반복해서 볼 수 있다.
- 서버와 독립 실행 월드의 `UACMassLocomotionProcessor`가 PostPhysics 복제 전에 수평 변위를 읽는다. 걷기와 달리기 진입 속도는 기본 10, 260cm/s다. 생성 직후나 한 프레임에 600cm를 초과해 이동하면 추정 속도를 초기화한다. 애니메이션은 위치를 쓰지 않는다.
- 전용 서버는 동작 요청을 보유한다. 표시 월드는 서버 시각과 NetworkID를 기준으로 재생한다. 근거리 정점 애니메이션 텍스처(VAT)와 원거리 임포스터는 ISM Custom Data 0번에 동작 인덱스, 1번에 재생 비율을 사용한다. 각 LOD 구간에 메시 하나가 필요하다.

서버 또는 독립 실행 Processor에서 동작이 시작될 때 한 번 요청한다. 매 프레임 호출하면 시작 시각이 계속 바뀐다. 예시의 `Combo` 키는 새 설정에 추가해야 한다.

```cpp
#include "Project_AshenCrown/Mass/Animation/ACMassAnimationTrait.h"

// ConfigureQueries에서 동작 요청과 공유 설정 등록
EntityQuery.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadWrite);
EntityQuery.AddConstSharedRequirement<FACMassAnimationParameters>();

// ForEachEntityChunk 내부에서 이번에 동작을 시작한 개체만 선택
const auto& Settings = Chunk.GetConstSharedFragment<FACMassAnimationParameters>();
auto Requests = Chunk.GetMutableFragmentView<FACMassAnimationRequestFragment>();
const bool bStarted = Requests[Index].PlayClip(Settings, TEXT("Combo"), Chunk.GetWorld()->GetTimeSeconds());
```

| 종료 방식 | 명시적으로 요청한 동작의 처리 |
| --- | --- |
| `Once` | 한 번 재생한 뒤 현재 이동 상태로 복귀 |
| `Loop` | 취소 또는 다음 요청까지 반복 |
| `Hold` | 마지막 포즈에서 취소 또는 다음 요청까지 유지 |

등록되지 않은 키는 `false`를 반환하며 이전 요청을 유지한다. 중단은 `CancelClip()`을 사용한다. 기존 4종 에셋과 `PlayAttack(서버시각)` 호출도 지원한다. 이 함수는 `Attack` 키를 찾으며 `CancelAttack()`은 기존 방식으로 요청한 공격만 취소한다. `Hold` 자체가 사망 처리나 엔티티 제거를 수행하지 않는다.

기존 Fast Array에 이동 동작, 요청 인덱스와 서버 시작 시각을 담는다. 서버와 클라이언트에 같은 빌드와 같은 순서로 베이크한 에셋이 필요하다. 전송 사이에 여러 요청이 들어오면 최신 요청만 전달되며, 만료된 단발 동작은 다시 재생하지 않는다. 피해·충돌·쿨다운·노티파이는 별도 게임 로직에서 처리한다.

개발 빌드에서는 `ac.Mass.Anim.Mode`의 값으로 -1(설정 복원), 0(대기), 1(걷기), 2(달리기), 3(공격 반복), 4(속도), 5(동작 비교)를 지정할 수 있다. `ac.Mass.Anim.Clip 4`는 0부터 센 다섯 번째 동작, `ac.Mass.Anim.Phase 0.5`는 중간 포즈를 미리 본다. 둘 다 -1로 해제한다. 서버가 명시적으로 요청한 유효 동작이 우선한다. `ac.Mass.Anim.Log 1`은 키별 수와 제출 수를 출력하고 0으로 끈다.

### 다른 클립과 외형으로 다시 굽기

프로젝트 루트에서 아래 명령을 실행한다. `$editor`에는 UE 5.9의 `UnrealEditor-Cmd.exe` 경로를 지정한다.
AnimToTexture는 변환 프로세스에서 켠다. `--clips` 뒤에 메시와 같은 스켈레톤의 30fps 시퀀스를 나열하고 같은 순서로 `--keys`, `--poses`, `--ends`를 지정한다.
예를 들어 6개 시퀀스라면 `--keys Idle Walk Jog Attack Combo Death --poses 6 14 18 12 10 10 --ends Loop Loop Loop Once Once Hold`를 사용한다.
기본 4개 시퀀스는 목록 인수를 생략할 수 있다. `--check`는 생성 전 검사, `--reuse`는 로컬 결과 재사용, `--showcase`는 시연 모드다.
원거리 포즈는 각각 16×8시점을 사용한다. `--side 4096 --tile 48`일 때 50포즈씩 분할하며 여러 장은 Texture2DArray에 묶는다.
페이지 해상도는 1024/2048/4096, 타일은 32/48/64다. 최대 16장, 채널 종류별 전체 면적은 4096² 8장까지다. 근거리 VAT는 위치·노멀 각각 4096² 이하다.
다른 모델은 [제작 스크립트](../../../../Scripts/Build-MassAnimation.py)의 `--mesh`, `--lod`, `--master`,
`--instances`, `--diameter`, `--center-z`도 맞춘다. WPO를 쓰지 않는 표면 재질 하나와 슬롯별 인스턴스가 필요하다.

```powershell
$project = (Resolve-Path .\Project_AshenCrown.uproject).Path
$bake = (Resolve-Path .\Scripts\Build-MassAnimation.py).Path
& $editor $project -run=pythonscript "-script=$bake --name MannyV2" -EnablePlugins=AnimToTexture -AllowCommandletRendering -RenderOffscreen -unattended -nosound -nop4
```

새 이름으로 생성된 `DA_Mass_MannyV2_Animated`를 스포너에 지정한다. 기존 에셋을 덮어쓰지 않는다.
속도 문턱과 재생 배속을 바꿀 때는 다시 구울 필요가 없다. `Saved/MassAnimation`의 TGA는 재임포트용이다.

## 연결별 전송 범위와 한도

서버가 5,000개를 시뮬레이션해도 각 원격 접속자에게는 주변 개체 중 최대 1,000개를 보낸다. 리슨 호스트는 서버 월드의 개체를 직접 사용한다. 렌더링할 개체 수는 각 월드의 시각화 LOD가 별도로 정한다.

| `DA_Mass_Cube` 복제 설정 | 값 |
| --- | --- |
| 근거리 / 중거리 / 원거리 | 0–10m / 10–30m / 30–120m |
| 변경 검사 목표 간격 | 0.05초 / 0.1초 / 0.2초 |
| 접속자별 복제 LOD 최대 수 | 각 1,000개. 최종 목록에는 아래 연결별 한도도 적용한다. |
| 전송 정보 | NetworkID, TemplateID, 위치 XYZ, Yaw |
| 위치와 방향의 전송 정밀도 | 0.1cm 단위 위치, 16비트 방향 |
| 변경 감지 | UE 5.9 Transform Handler의 기본 허용치인 축별 1cm, Yaw 약 0.25도 |

`Config/DefaultMass.ini`의 `[/Script/Project_AshenCrown.ACMassClientBubbleInfo]`에서 서버 기준값을 정한다. 이 Bubble을 쓰는 모든 스포너와 엔티티 종류가 한 연결의 한도를 공유한다. 값을 바꾼 뒤 서버를 다시 시작한다.

| 설정 | 기본값 | 적용 방법 |
| --- | ---: | --- |
| `MaxAgentsPerConnection` | 1,000 | 접속자별 목록 상한. 현재 코드에서 1~1,000 사이로 제한한다. |
| `MaxAddsPerUpdate` | 96 | 정상 상태에서 직렬화 사이에 허용하는 신규 등록 수다. |
| `MaxBurstAddsPerUpdate` | 144 | 대기가 96개를 넘으면 최대 0.4초 동안 추가 허용량을 높인다. 새 가속 구간은 1초 간격으로만 연다. |
| `DeltaBudgetBytes` | 12,288 | Fast Array 델타가 이 크기를 넘으면 0.25초간 추가와 검사 한도를 절반으로 줄인다. 삭제 대기가 교체 묶음 두 배를 넘을 때도 감속한다. 0이면 감속을 끈다. |
| `CombatReserveSlots` | 16 | 공격 예고의 발신자와 근접 대상만 추가 진입에 사용할 수 있다. 중요 태그만으로는 이 자리를 사용하지 않는다. |
| `MaxSwapsPerUpdate` | 24 | 일반 교체에서 먼저 등록해 둘 수 있는 수와 한 번에 순위로 제외할 수 있는 수다. |
| `RetentionSeconds` | 0.20 | 순위 밖으로 밀린 기존 대상을 유지하는 시간이다. 다시 순위 안에 들면 타이머가 초기화된다. |
| `DestinationLimit` | 192 | 접속자가 사전 요청한 목적지에 우선 등록할 최대 수다. 일반 목표 수와 256개 중 작은 값이 설정 상한이다. |
| `MaxPoseChecksPerUpdate` | 288 | 기존 개체의 위치·Yaw 검사 기회 수. 허용치보다 큰 변경만 전송한다. |
| `CombatRadiusCm` | 1,000 | 카메라와 소유 Pawn 중 더 가까운 쪽을 기준으로 근접 개체를 고른다. 0이면 이 우선순위를 끈다. |
| `CombatLeadCm` | 250 | 전투 반경 바깥 2.5m까지 후보를 미리 확보한다. 실제 근접 집계에는 전투 반경만 사용한다. |
| `RetentionDistanceCm` | 150 | 일반 개체의 순위를 비교할 때 이미 목록에 있으면 거리에서 최대 1.5m를 빼서 잦은 교체를 줄인다. |

1. 서버의 `UACMassReplicator`가 연결별 후보를 모은다. `PreReplication`에서 모든 청크의 후보를 종합하고, 다음 Mass 처리 때 실제 Transform을 다시 읽는다.
2. 활성 예고의 공격자, 근접 개체, `FACMassReplicationPriorityTag` 보유 개체, 확정 목적지, 나머지 순으로 선발한다. 같은 그룹에서는 거리와 NetworkID로 결정한다. 목적지 후보는 도착점에서 가까운 순서로 먼저 들어온다. 공격자 본체가 전송 범위 바깥에 있어도 예고는 전달할 수 있다.
3. 검사 기회가 부족하면 절반까지 근접·중요 대상에 먼저 배정하고 남은 기회는 다음 검사 예정 시각 순으로 쓴다. 생성과 변경은 Fast Array가 성공적으로 기록할 때까지 미전송 수에 포함한다. 재전송, 삭제, 채널 헤더에 따라 실제 바이트 수는 달라진다.
4. 삭제 데이터가 지연되거나 손실될 때 새 항목이 먼저 도착할 수 있다. 서버는 이전에 기록한 개체를 제거하면 그 자리를 일단 비워 둔다. 클라이언트에서 서버의 목록과 ID 대조 값이 일치할 때 연결 단위로 `ServerConfirmRemovals`를 호출한다. 서버가 확인받은 수만큼 자리를 다시 쓴다. 이 과정은 개별 적의 이동이나 사망 판정에 관여하지 않는다.
5. 기본 일반 목표는 **1,000 − 16 − 24 = 960개**다. 기존 대상의 순위가 계속 낮을 때 새 대상을 먼저 등록하고 다음 갱신부터 초과분을 정리한다. 이미 등록된 수와 삭제 확인 대기의 합계가 1,000개를 넘지 않는다. 긴급 대상이 많을 때는 목표가 1,000개까지 올라간다. 전부 긴급 대상이면 한도를 넘는 적은 대기하거나 제외된다.
6. 파괴와 실제 복제 범위 이탈에는 일반 교체 유예를 적용하지 않는다. 멀리 이동하면 출발지 항목이 즉시 빠져 총수가 감소할 수 있다. 목적지 사전 준비 중 삭제 확인이 150ms 이상 걸리면 한 묶음까지 미리 비울 수 있다. 전투 전용 여유 공간은 유지한다.

검사 간격은 수신 주기를 보장하지 않는다. 스케일, Pitch/Roll, 속도 벡터, 경로, 피해 판정은 전송하지 않는다. 동작 요청이 있는 적은 이동 동작과 요청 클립 인덱스, 시작 시각을 추가로 복제한다. 직렬화 형식이나 최대 수를 바꿀 때는 초기 접속, 재진입, 패킷 손실 시의 데이터 크기를 다시 확인한다.

## 목적지 준비와 공격 예고

공개 API는 `Source/Project_AshenCrown/Public/ACMassSignals.h`에 있다. C++에서는 게임 스레드의 `World->GetSubsystem<UACMassSignals>()`, 블루프린트에서는 월드 서브시스템 `ACMassSignals`를 사용한다. 등록과 취소는 서버에서 실행한다. AI, 이동 실행과 피해 처리는 각 담당 코드에 남는다. 서버와 클라이언트에 같은 버전의 코드를 배포한다.

### 포탈이나 층 이동 전에 호출할 순서

1. 목적지가 확정되면 서버에서 `PrepareDestination(Player, Center, RadiusCm, TimeoutSeconds)`을 한 번 호출하고 반환된 티켓을 보관한다. 0은 실패다. 거리 단위는 cm이며 기본 반경은 1,000cm, 기본 제한 시간은 3초다. 상한은 3,000cm와 10초다. 같은 플레이어에게 다시 요청하면 이전 요청이 무효가 된다.
2. 서버는 소유 연결의 기존 Mass 목록에 목적지 주변 후보를 보강한다. 클라이언트는 최신 목록의 모든 ID로 Mass 엔티티를 찾은 뒤 확인 응답을 보낸다. `GetDestinationProgress(Player, Ticket, Available, Requested, bConfirmed)`가 거짓이면 요청이 끝났거나 유효하지 않다. 참이면 반경 내 후보 수, 선택 수, 선택한 목록 수신 여부를 읽는다.
3. `IsDestinationReady(Player, Ticket)`은 선택한 목록을 확인했고 제외된 후보가 없을 때 참이다. 후보가 0개여도 빈 목록을 확인하면 참이다. 리슨 호스트는 서버 월드를 직접 사용하므로 즉시 참이다. 수신 여부는 참고 정보다. 지형 스트리밍, 안전한 도착 지점, 실제 전환 시점, 시간 초과 시 취소나 대체 지점 선택은 호출자가 결정한다.
4. 이동 후 정상 시야가 갱신되거나 이동을 취소하면 `CancelDestination(Player, Ticket)`을 호출한다. 새 목적지를 오래된 티켓으로 취소할 수 없다. 도착지의 후보가 바뀌면 최신 목록을 다시 확인한다.

### 원형 공격 예고

```cpp
#include "ACMassSignals.h"

// 서버에서 확정한 바닥 중심과 반경, 현재 월드 시각 기준 타격 예정 시각
UACMassSignals* Signals = World->GetSubsystem<UACMassSignals>();
const double Impact = World->GetTimeSeconds() + 1.2;
const int32 WarningID = Signals->PublishAttackWarning(GroundCenter, 350.f, Impact, SourceNetID, TargetPlayer);

// 해당 공격을 취소할 때만 실행
if (bCancelled && WarningID != 0)
{
    Signals->CancelAttackWarning(WarningID);
}
```

- `GroundCenter`는 월드 바닥 좌표, `SourceNetID`는 `FMassNetworkIDFragment.NetID.GetValue()`의 값이다. 환경 공격은 0을 사용한다. `TargetPlayer`가 지정되면 해당 플레이어에게만 전송한다. 생략하면 공격 반경에 `WarningMarginCm`(기본 1,500cm)을 더해 현재 위치나 준비 중인 목적지 주변의 플레이어를 찾는다.
- 별도 소유자 전용 액터가 활성 목록을 유지한다. 중도 접속자는 진행 중인 예고를 받는다. 월드당 최대 512개를 등록하며 실패 시 0을 반환한다. 플레이어별로 타격 예정 시각이 빠른 32개를 우선 전송한다. 혼잡한 연결에서의 전송 지연이나 지나치게 짧은 예고의 도착을 보장하지 않는다.
- `GetLocalWarnings()`는 로컬 표시용 목록이다. 기본 표시는 고정된 바깥 원과 서버 시각에 맞춰 커지는 안쪽 원이다. `Config/DefaultMass.ini`의 `ACMassSignals` 섹션에서 `bDrawWarningRings=False`로 기본 표시를 끄고 팀 이펙트로 대체할 수 있다. 취소나 예정 시각 도달 시 표시를 지운다. 예고 등록은 애니메이션 재생이나 피해 적용을 시작하지 않는다.

## 개발 중 문제 추적

플레이 중인 창의 콘솔에서 명령을 실행하고 Output Log에서 `LogACMass`로 필터링한다. 평소에는 추적과 관찰이 꺼져 있다. Shipping 빌드에는 아래 명령과 진단 로그가 포함되지 않는다.

**같은 적의 상태를 서버와 클라이언트에서 비교하는 순서**

1. 클라이언트에서 `ac.Mass.Dump`를 실행한다. 로그의 `ExampleID`는 이 월드에서 확인한 복제 대상 중 하나다. 아래의 `1`을 확인하려는 실제 ID로 바꾼다. 독립 실행에서 ID가 없으면 `ac.Mass.Watch all 10`을 사용한다.
2. 서버와 클라이언트 각각에서 `ac.Mass.Watch 1 10`을 실행하고 문제를 재현한다. 짧은 공격이나 삭제처럼 표본 사이에 지나갈 수 있는 이벤트는 재현 전에 `ac.Mass.TraceID 1`도 켠다.
3. `Event=WatchComplete`가 뜨면 양쪽에서 `ac.Mass.Report 1`을 실행한다. `Event=ReportSaved`의 `Path`에서 각 파일을 연다. `TraceID`를 켰다면 `ac.Mass.TraceID 0`으로 끄고 Output Log의 이벤트도 함께 확인한다.
4. 두 파일에서 `World`, `Mode`, `NetID`를 먼저 확인한다. `ServerSec`는 클라이언트에서 보정한 서버 시각이며 GameState 준비 전에는 월드 시각이다. 비슷한 시점의 값을 비교하고 `Frame`은 같은 프로세스 안에서만 순서 판단에 쓴다.

| 명령 | 확인할 내용 |
| --- | --- |
| `ac.Mass.Dump` | 현재 월드의 수량, 메시별 등록 수와 연결별 목록을 한 번 조회한다. `ExampleID`에서 추적할 ID를 고른다. |
| `ac.Mass.Dump 1` | ID 1의 실제 좌표(`Entity`)와 연결별 복제 좌표(`BubblePose`)를 비교한다. |
| `ac.Mass.Watch all 10` | 이 월드의 수량·복제·표시·동작 변화를 게임 시간 0.5초 간격으로 기록한다. 시간은 1~60초, 생략 시 10초다. |
| `ac.Mass.Watch 1 10` | 전체 수치와 ID 1의 실제 위치, 표시 LOD, 이동 판정, 동작 시작 시각과 재생 상태를 함께 기록한다. |
| `ac.Mass.Watch off` | 관찰을 즉시 끝내고 지금까지의 표본을 유지한다. |
| `ac.Mass.Report 1` | 현재 조회 결과와 이 월드의 최근 관찰 기록을 UTF-8 파일로 저장한다. ID를 생략하면 전체 수치를 조회한다. |
| `ac.Mass.TraceID 1` | 지금부터 ID 1의 추가·변경·제거 이벤트를 기록한다. 숫자를 생략하면 현재 설정을 보여 준다. |
| `ac.Mass.TraceID 0` | 추적을 끈다. |
| `ac.Mass.Audit 1` | 서버와 각 원격에서 활성화해 근접 ID와 공격 예고의 수신·표시 시각을 대조한다. 계측 트래픽이 추가되므로 검사 후 `ac.Mass.Audit 0`으로 끈다. |
| `Log LogACMass Verbose` | 이후의 클래스 등록과 격자 생성 내역을 출력한다. `Log LogACMass Log`로 기본 수준으로 돌아간다. |

관찰 기록은 월드당 최근 한 번만 유지한다. 새 관찰을 시작하거나 맵을 떠나기 전에 저장한다. 보고서의 `[Last Watch]`에는 직전 관찰의 `Target`이 표시되므로 현재 조회한 ID와 같은지 확인한다. 파일은 실행 환경의 `Saved/MassDiagnostics` 아래에 생성되며 이름에 네트워크 역할과 대상이 들어간다. 일반 로그와 `TraceID` 이벤트는 Output Log에서 확인한다.

`TraceID`는 프로세스 단위이므로 한 프로세스의 PIE 월드에는 함께 적용된다. 별도 프로세스의 서버와 클라이언트에서는 각각 설정한다. 재생성된 엔티티는 ID가 달라질 수 있다. 시작 시점부터 생성 내역을 보려면 실행 인자에 `-LogCmds="LogACMass Verbose"`를 추가한다.

**`Event=Hint`와 함께 확인할 항목**

| 관찰 결과 | 점검 순서 |
| --- | --- |
| `NoEntities`, `TargetAbsent`, `OutsideBubble` | 서버의 `Spawner`와 `Entity`, 연결별 `Bubble`의 `Found`, 원격의 `Matches` 순서로 확인한다. |
| `ConnectionLimit`, `PendingRemoval` | 서버의 `Budget`에서 `Cap`, `Candidates`, `Waiting`, `HeldSlots`를 비교한다. 한도 적용이나 일시적인 삭제 대기는 정상일 수 있다. |
| `Dedicated`, `OffLOD`, `NoInstances` | 전용 서버의 표시 등록 0개는 정상이다. 표시 월드에서 대상의 `LOD`와 `Representation`을 확인한 다음 메시별 `ISM` 수량을 확인한다. 등록 수는 GPU 컬링 전 수치다. |
| `NoAnimationTrait`, `AnimationData` | 정적 큐브에는 동작 데이터가 없어도 된다. 애니메이션을 기대했다면 Trait, 재생 Fragment와 재질 구성을 확인한다. |
| `Showcase`, `ModeOverride`, `ClipOverride`, `FixedPhase` | `ConfigMode`와 `PlaybackConfig`를 대조한다. 실제 이동에 반응하려면 `BySpeed`로 설정하고 `ac.Mass.Anim.Mode -1`, `ac.Mass.Anim.Clip -1`, `ac.Mass.Anim.Phase -1`로 강제 재생을 해제한다. |
| `EntityData` | `InvalidTransform` 또는 `DuplicateID`에 표시된 첫 개체부터 이동 계산과 생성·제거 순서를 확인한다. |

- `AnimEntities`는 동작 요청 Fragment를 가진 개체 수다. 서버의 `SpeedCmSec`는 보정된 수평 속도이고 `Locomotion`은 판정한 이동 동작이다. 클라이언트는 수신한 `Locomotion`, `ActionIndex`, `ActionStart`를 사용한다. `ActionStart=0`은 취소 상태이고, `ActionIndex=255`는 기존 공격 키 조회용 예약 값이다. 실제 재생 중인 동작과 진행률은 `Clip`, `Phase`에서 확인한다.
- `Event=Clip`은 키별 재생 수, `ClipTypes`는 현재 재생 중인 키 종류 수, `ActiveBlends`는 보간 중인 개체 수다. `InvalidClips`가 있으면 같은 순서의 베이크 설정과 빌드를 사용하는지 확인한다.
- `Transforms`는 월드에서 조회한 Transform 보유 개체 수다. `Replicated`는 그중 유효한 NetworkID와 템플릿 Fragment가 있는 개체 수다. 다른 Mass 개체도 포함되며 Standalone에서 `Replicated=0`은 정상이다.
- `InvalidTransforms`는 유효하지 않은 Transform 수다. ID를 지정하면 `Matches`는 일치하는 개체 수, `Found`는 해당 연결의 목록에 ID가 있는지를 나타낸다. `Items`의 합계는 같은 ID가 여러 연결에 있으면 중복 집계한다. `Client=-1`은 서버 연결 슬롯을 알 수 없다는 뜻이다.

서버의 `Event=Budget`과 `Event=Bubble`을 같은 `Client` 번호로 비교한다.

- `Candidates`는 최근 계획의 후보 수, `Selected`는 유지·신규 등록 권한을 받은 수, `Waiting`은 목표에 들었으나 아직 등록되지 않은 수다. 현재 목록 길이는 `Items`에서 확인한다. `HeldSlots`는 클라이언트의 삭제 확인을 기다리는 자리 수다. 패킷 손실이나 지연이 있으면 목록을 교체할 때 `Items`가 일시적으로 줄어들 수 있다.
- `Combat`과 `Important`는 각각 근접·중요 후보 수이며 서로 겹칠 수 있다. `PeakOverflow`는 근접 후보가 한도를 넘은 최대 개수다. 첫 초과 때 해당 연결에서 `Event=CombatOverflow` 경고를 한 번 기록한다.
- `PeakAdds`, `PeakChecks`, `PeakChanged`는 각각 신규 등록, 위치 검사, 변경 대기 수의 최고 기록이다. `Deltas`, `DeltaBytes`, `PeakDeltaBytes`는 Fast Array가 기록한 횟수와 누적·최대 크기다. 연결 전체 전송량은 별도로 측정한다. 최고 기록은 전체 삭제 후에도 연결이 유지되는 동안 남는다.

**접속자별 누락 확인**

- 서버 `Event=Policy`의 `Normal`과 `Target`은 일반 목표와 현재 목표다. `CombatMissing`과 `MissingID`는 근접 후보 중 아직 서버 목록에 없는 수와 예시 ID다. 최초 접속도 최고 기록에 포함된다. `PeakHeld`, `PeakConfirmMs`, `PeakWaitMs`는 최대 확인 대기 자리, 삭제 확인을 기다린 구간, 계획 시점의 가장 긴 등록 대기 시간이다.
- `BurstPlans`, `ThrottledPlans`, `PreloadPlans`는 신규 등록 가속, 감속, 목적지 준비를 위한 선제 퇴출 허용 횟수다. `LastBytes`는 마지막 Fast Array 델타 크기다. `DeltaBudgetBytes`는 감속 기준이므로 단일 패킷의 최대 크기로 해석하지 않는다.
- 서버 `Event=Coverage`의 `Truncated`가 0인지 본다. `At`이 -1이면 계측이 꺼져 있다. 계측은 최대 256개 근접 ID를 대조한다. 원격의 `RemoteMissing`은 수신한 표본 중 해당 월드에 없는 개체 수다. `NoRepresentation`은 엔티티가 있지만 아직 표현이 선택되지 않은 수다. 시각화 거리, 프레임 순서와 가림 판정도 함께 확인한다.
- `Event=WarningSend`, `WarningReceive`, `WarningDisplay`, `WarningAck`를 `Warning`과 `Source`로 연결한다. `Entity`는 본체 최초 수신 시각, `Representation`은 첫 표현 확인 시각, `Ring`은 표시용 선 제출 시각이다. -1은 미관측이다. 제출과 GPU 픽셀 출력은 구분한다. `LeadMs`는 원격 추정 서버 시각 기준 여유, `AckRemainingMs`는 서버가 응답을 받은 시점의 여유다.
- `Event=Signals`의 `Late`, `LateSubmitted`는 `MinimumWarningSeconds`(기본 0.35초)보다 여유가 짧았던 수신과 표시 횟수다. `UnconfirmedAtImpact`는 예정 시각까지 서버에서 수신을 확인하지 못한 수다. 실제 원격 미수신 여부는 클라이언트 기록까지 대조한다. `PeakOverflow`는 연결당 동시에 32개를 넘긴 최대 예고 수다.

**원격에서만 이동이 보이지 않을 때**

1. 서버에서 `ac.Mass.Dump 1`로 해당 ID의 `Entity`가 바뀌는지 본다. 그대로라면 서버 이동 처리와 실행 순서를 확인한다.
2. 서버의 `ServerAdd`와 `ServerDirty`는 연결별 목록에 새 항목이나 변경이 생긴 시점이다. 누락되면 해당 연결의 `Found`, 복제 거리, 갱신 간격과 허용치를 확인한다.
3. 원격의 `ClientAdd`와 `ClientChange`는 수신 시점이다. 이후 `ac.Mass.Dump 1`로 실제 반영 여부를 확인한다. 양쪽 위치와 Yaw를 비교할 때는 전송 정밀도를 고려한다. 실제 좌표가 맞으면 시각화 LOD를 확인한다.
4. `ServerRemove`는 연결별 목록에서 빠지는 경로이고 `ServerDestroy`는 서버 엔티티 파괴에 따른 연결별 정리다. 원격에서는 두 경우 모두 `ClientRemove`가 발생할 수 있다.

`Dump`와 `Report`는 실행할 때 한 번, `Watch`는 표본마다 월드를 순회한다. 성능 측정 전에는 관찰을 끈다. CPU 비용은 Unreal Insights에서 `-trace=cpu`로 기록하고 `ACMass_GenerateGrid`, `ACMass_ReplicateChunk`, `ACMass_PlanConnection`, `ACMass_CleanupDestroyed`, `ACMass_ClientAdd`, `ACMass_ClientChange`, `ACMass_Interpolate`, `ACMass_Locomotion`, `ACMass_Animation` 구간을 찾는다.

## 에디터에서 복제 확인

1. `MassEffect_Test`의 `MassSpawner_Cube`에서 Count를 확인한다. 5,000개 검증은 Count 5,000을 사용한다. PIE의 **Play As Listen Server**에서 **Number of Players = 4**로 실행한다.
2. 목록이 채워진 뒤 `ac.Mass.Dump`로 서버의 `Replicated`와 연결별 `Items`를 확인한다. 이 맵에서 다른 복제용 Mass 개체가 없고 주변에 대상이 충분하면 서버 5,000개와 원격 3명 각각 기본 목표 960개다. 전용 서버에 4명이 접속하면 원격 목록은 4개다.
3. 두 플레이어를 서로 다른 위치로 옮겨 각자의 가까운 ID가 전달되는지 확인한다. 중도 접속과 범위 이탈·복귀 후에도 해당 연결의 `Found`와 원격의 `Matches`를 비교한다. 목록이 비어 있다면 `LogNetPartialBunch`, 템플릿 등록과 `Waiting`, `HeldSlots`의 변화를 확인한다. `HeldSlots`가 계속 남으면 양쪽 빌드가 일치하는지, Bubble 소유자와 RPC 연결이 유효한지 확인한다.

## 팀 공유

Git 코드와 UVCS 에셋을 함께 동기화하고 에디터 타깃을 빌드한다. 레벨의 Spawner는 World Partition 외부 액터라서 `.umap`만 전달하면 해당 설정이 누락된다.

- `Content/Developers/dnj45/Mass/Config/DA_Mass_Cube.uasset`
- `Content/Mass/Impostors/`의 `M_MassImp_Cube.uasset`, `T_MassImp_Cube_ColorMask.uasset`, `T_MassImp_Cube_Normals.uasset`
- `Content/__ExternalActors__/Developers/dnj45/MassEffect_Test/5/4Z/EC82GGV4JY2HGRCV27X2ZY.uasset`

애니메이션 예제는 아래 파일도 함께 동기화한다.

- `Content/Developers/dnj45/MassEffect_Animated.umap`
- `Content/Developers/dnj45/Mass/Config/DA_Mass_Manny_Animated.uasset`과 `Content/Developers/dnj45/Mass/Animated/`
- `Content/__ExternalActors__/Developers/dnj45/MassEffect_Animated/`과 `Content/__ExternalObjects__/Developers/dnj45/MassEffect_Animated/`

스탯 예제를 사용할 때는 `Content/Developers/dnj45/Mass/Config/`의 `DT_EntityStats.uasset`과 `DA_Mass_Manny_Stats.uasset`도 UVCS로 함께 동기화한다.
