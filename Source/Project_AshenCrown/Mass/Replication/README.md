# Mass 엔티티 복제와 이동 연동

UE 5.9 · `/Game/Developers/dnj45/MassEffect_Test` · 기본 설정 `DA_Mass_Cube`

## 이동 담당자가 연결할 지점

1. 이동 Processor는 `EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone`에서 실행한다. 리슨 호스트도 서버 경로를 사용한다. 이동 대상은 팀에서 정의한 이동용 Tag나 Fragment로 한정한다.
2. 서버에서 `FTransformFragment`의 월드 위치(cm)와 회전(Yaw)을 갱신한다. 엔진의 `UMassReplicationProcessor`가 PostPhysics에서 읽는다. 같은 프레임에 반영하려면 PrePhysics 등 더 이른 단계에서 쓰거나 실행 순서를 지정한다.
3. 원격 클라이언트의 `FTransformFragment`는 복제 수신기가 갱신한다. 클라이언트에서 AI나 경로 계산을 중복 실행하면 수신 위치를 덮어쓴다. 추후 보간을 추가할 때는 `FACMassClientBubbleHandler::ApplyChange`에서 수신 목표를 별도 Fragment에 전달하고 표시 위치를 갱신하는 방식으로 한 곳에서 조정한다.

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

### 다시 굽기

에디터 타깃을 빌드하고 에디터를 닫은 후 프로젝트 루트의 PowerShell에서 실행한다. `$editor`에는 설치된 UE 5.9의 `UnrealEditor-Cmd.exe` 경로를 지정한다. 출력은 `/Game/Mass/Impostors`와 대상 설정에 저장된다. `Saved/MassImpostors`의 TGA는 생성 과정에서만 사용한다.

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

- 서버와 독립 실행 월드에서 `UACMassLocomotionProcessor`가 PostPhysics 복제 전에 수평 위치 변화를 읽는다. 기본 걷기와 달리기 진입 속도는 10, 260cm/s다. 처음 생성되거나 한 번에 600cm를 초과해 이동하면 속도를 초기화한다. 애니메이션이 위치를 바꾸지 않는다.
- 전용 서버는 이동 동작과 공격 시작 시각을 관리한다. 클라이언트와 리슨 호스트는 `UACMassAnimationProcessor`가 서버 시각과 NetworkID로 재생 비율을 정한다. 근거리는 정점 애니메이션 텍스처(VAT), 원거리는 16방향 × 8고도 × 50포즈 임포스터다. LOD별 메시 하나를 쓰고, ISM Custom Data의 0번과 1번을 각각 동작 ID와 재생 비율에 할당한다.
- `FACMassAnimationRequestFragment`를 읽기·쓰기로 요구하는 서버 또는 독립 실행 Processor에서 공격 시작 시 한 번만 호출한다. 서버 월드 시각을 사용하고 공격 종료 후의 대기·이동 복귀는 재생기가 처리한다.

```cpp
#include "Project_AshenCrown/Mass/Animation/ACMassAnimationTrait.h"

// ConfigureQueries에서 등록한다.
EntityQuery.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadWrite);

// ForEachEntityChunk 내부에서 이번에 공격을 시작한 개체의 인덱스를 사용한다.
auto Requests = Chunk.GetMutableFragmentView<FACMassAnimationRequestFragment>();
Requests[Index].PlayAttack(Chunk.GetWorld()->GetTimeSeconds());
// 피격 등으로 중단하려면 Requests[Index].CancelAttack()을 호출한다.
```

기존 Fast Array에 이동 동작과 공격 시작 시각을 실어 보낸다. 서버와 클라이언트 모두 같은 버전으로 빌드한다.
개체별 최신 요청만 유지하므로 전송 간격 내의 여러 공격은 합쳐질 수 있다. 만료된 요청은 재생하지 않는다.
피해, 쿨다운, 충돌 및 애니메이션 노티파이는 이 표시 기능의 범위에 포함되지 않는다.

개발 빌드에서는 `ac.Mass.Anim.Mode`의 값을 -1(설정 복원), 0(대기), 1(걷기), 2(달리기),
3(공격 반복), 4(속도), 5(동작 비교)로 바꿀 수 있다. `ac.Mass.Anim.Phase 0.5`로 반복 동작의 중간 포즈를 확인하고
`ac.Mass.Anim.Phase -1`로 재생한다. 서버의 일회성 공격이 우선한다. `ac.Mass.Anim.Log 1`로 개체 수와 ISM 제출 수를
확인한다. LOD 전환 프레임에는 이전 메시도 함께 제출될 수 있다. 0으로 로그를 끈다.

### 다른 클립과 외형으로 다시 굽기

프로젝트 루트에서 아래 명령을 실행한다. `$editor`에는 UE 5.9의 `UnrealEditor-Cmd.exe` 경로를 지정한다.
에디터 실행에 필요한 AnimToTexture는 이 명령에서만 켠다. 기본 클립을 교체할 때는 `--clips` 뒤에
같은 스켈레톤의 30fps 시퀀스 네 개를 대기, 걷기, 달리기, 공격 순으로 입력한다.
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
| `MaxAddsPerUpdate` | 96 | 한꺼번에 들어온 개체를 여러 번에 나눠 등록한다. |
| `MaxPoseChecksPerUpdate` | 288 | 기존 개체의 위치·Yaw 검사 기회 수. 허용치보다 큰 변경만 전송한다. |
| `CombatRadiusCm` | 1,000 | 카메라와 소유 Pawn 중 더 가까운 쪽을 기준으로 근접 개체를 고른다. 0이면 이 우선순위를 끈다. |
| `CombatLeadCm` | 250 | 전투 반경 바깥 2.5m까지 후보를 미리 확보한다. 실제 근접 집계에는 전투 반경만 사용한다. |
| `RetentionDistanceCm` | 150 | 일반 개체의 순위를 비교할 때 이미 목록에 있으면 거리에서 최대 1.5m를 빼서 잦은 교체를 줄인다. |

1. 서버의 `UACMassReplicator`가 연결별 후보를 모은다. `PreReplication`에서 모든 청크의 후보를 종합하고, 다음 Mass 처리 때 실제 Transform을 다시 읽는다.
2. 복제 범위 안에서 근접 개체, 중요 개체, 일반 개체 순으로 선발한다. 같은 그룹이면 거리가 가까운 순, 마지막에는 NetworkID가 작은 순이다. 근접 그룹 안에서도 중요 개체를 먼저 보낸다. 보스처럼 우선할 종류에는 서버의 엔티티 구성에 `FACMassReplicationPriorityTag`를 추가한다. 이 태그는 클라이언트에 전투 정보를 보내지 않는다.
3. 검사 기회가 부족하면 절반까지 근접·중요 대상에 먼저 배정하고 남은 기회는 다음 검사 예정 시각 순으로 쓴다. 생성과 변경은 Fast Array가 성공적으로 기록할 때까지 미전송 수에 포함한다. 재전송, 삭제, 채널 헤더에 따라 실제 바이트 수는 달라진다.
4. 삭제 데이터가 지연되거나 손실될 때 새 항목이 먼저 도착할 수 있다. 서버는 이전에 기록한 개체를 제거하면 그 자리를 일단 비워 둔다. 클라이언트에서 서버의 목록과 ID 대조 값이 일치할 때 연결 단위로 `ServerConfirmRemovals`를 호출한다. 서버가 확인받은 수만큼 자리를 다시 쓴다. 이 과정은 개별 적의 이동이나 사망 판정에 관여하지 않는다.
5. 최초 접속이나 순간이동 직후에는 목록이 단계적으로 채워진다. 1,000개를 채우려면 기본값에서 최소 11회에 걸쳐 신규 항목을 기록해야 한다. 근접 개체만 1,000개를 초과하면 일부는 원격에 보이지 않는다. 공격 가능한 적이 이 상황에 놓이면 스폰 밀도나 공격 대상 정책을 조정해야 한다.

검사 간격은 수신 주기를 보장하지 않는다. 스케일, Pitch/Roll, 속도 벡터, 경로, 피해 판정은 전송하지 않는다. 애니메이션을 사용하는 적은 이동 동작과 공격 시작 시각을 추가로 복제한다. 직렬화 형식이나 최대 수를 바꿀 때는 초기 접속, 재진입, 패킷 손실 시의 데이터 크기를 다시 확인한다.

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
| `ac.Mass.Watch 1 10` | 전체 수치와 ID 1의 실제 위치, 표시 LOD, 이동 판정, 공격 시작 시각과 재생 상태를 함께 기록한다. |
| `ac.Mass.Watch off` | 관찰을 즉시 끝내고 지금까지의 표본을 유지한다. |
| `ac.Mass.Report 1` | 현재 조회 결과와 이 월드의 최근 관찰 기록을 UTF-8 파일로 저장한다. ID를 생략하면 전체 수치를 조회한다. |
| `ac.Mass.TraceID 1` | 지금부터 ID 1의 추가·변경·제거 이벤트를 기록한다. 숫자를 생략하면 현재 설정을 보여 준다. |
| `ac.Mass.TraceID 0` | 추적을 끈다. |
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
| `Showcase`, `ModeOverride`, `FixedPhase` | `ConfigMode`와 `PlaybackConfig`를 대조한다. 실제 이동에 반응하려면 `BySpeed`로 설정하고 `ac.Mass.Anim.Mode -1`, `ac.Mass.Anim.Phase -1`로 강제 재생을 해제한다. |
| `EntityData` | `InvalidTransform` 또는 `DuplicateID`에 표시된 첫 개체부터 이동 계산과 생성·제거 순서를 확인한다. |

- `AnimEntities`는 동작 요청 Fragment를 가진 개체 수다. 서버의 `SpeedCmSec`는 보정된 수평 속도이고 `Locomotion`은 판정한 이동 동작이다. 클라이언트는 수신한 `Locomotion`과 `AttackStart`를 사용한다. 실제 재생 중인 동작과 진행률은 `Clip`, `Phase`에서 확인한다.
- `Transforms`는 월드에서 조회한 Transform 보유 개체 수다. `Replicated`는 그중 유효한 NetworkID와 템플릿 Fragment가 있는 개체 수다. 다른 Mass 개체도 포함되며 Standalone에서 `Replicated=0`은 정상이다.
- `InvalidTransforms`는 유효하지 않은 Transform 수다. ID를 지정하면 `Matches`는 일치하는 개체 수, `Found`는 해당 연결의 목록에 ID가 있는지를 나타낸다. `Items`의 합계는 같은 ID가 여러 연결에 있으면 중복 집계한다. `Client=-1`은 서버 연결 슬롯을 알 수 없다는 뜻이다.

서버의 `Event=Budget`과 `Event=Bubble`을 같은 `Client` 번호로 비교한다.

- `Candidates`는 최근 계획의 후보 수, `Selected`는 목표 수, `Waiting`은 목표에 들었으나 아직 등록되지 않은 수다. 현재 목록 길이는 `Items`에서 확인한다. `HeldSlots`는 클라이언트의 삭제 확인을 기다리는 자리 수다. 패킷 손실이나 지연이 있으면 목록을 교체할 때 `Items`가 일시적으로 줄어들 수 있다.
- `Combat`과 `Important`는 각각 근접·중요 후보 수이며 서로 겹칠 수 있다. `PeakOverflow`는 근접 후보가 한도를 넘은 최대 개수다. 첫 초과 때 해당 연결에서 `Event=CombatOverflow` 경고를 한 번 기록한다.
- `PeakAdds`, `PeakChecks`, `PeakChanged`는 각각 신규 등록, 위치 검사, 변경 대기 수의 최고 기록이다. `Deltas`, `DeltaBytes`, `PeakDeltaBytes`는 Fast Array가 기록한 횟수와 누적·최대 크기다. 연결 전체 전송량은 별도로 측정한다. 최고 기록은 전체 삭제 후에도 연결이 유지되는 동안 남는다.

**원격에서만 이동이 보이지 않을 때**

1. 서버에서 `ac.Mass.Dump 1`로 해당 ID의 `Entity`가 바뀌는지 본다. 그대로라면 서버 이동 처리와 실행 순서를 확인한다.
2. 서버의 `ServerAdd`와 `ServerDirty`는 연결별 목록에 새 항목이나 변경이 생긴 시점이다. 누락되면 해당 연결의 `Found`, 복제 거리, 갱신 간격과 허용치를 확인한다.
3. 원격의 `ClientAdd`와 `ClientChange`는 수신 시점이다. 이후 `ac.Mass.Dump 1`로 실제 반영 여부를 확인한다. 양쪽 위치와 Yaw를 비교할 때는 전송 정밀도를 고려한다. 실제 좌표가 맞으면 시각화 LOD를 확인한다.
4. `ServerRemove`는 연결별 목록에서 빠지는 경로이고 `ServerDestroy`는 서버 엔티티 파괴에 따른 연결별 정리다. 원격에서는 두 경우 모두 `ClientRemove`가 발생할 수 있다.

`Dump`와 `Report`는 실행할 때 한 번, `Watch`는 표본마다 월드를 순회한다. 성능 측정 전에는 관찰을 끈다. CPU 비용은 Unreal Insights에서 `-trace=cpu`로 기록하고 `ACMass_GenerateGrid`, `ACMass_ReplicateChunk`, `ACMass_PlanConnection`, `ACMass_CleanupDestroyed`, `ACMass_ClientAdd`, `ACMass_ClientChange` 구간을 찾는다.

## 에디터에서 복제 확인

1. `MassEffect_Test`의 `MassSpawner_Cube`에서 Count를 확인한다. 5,000개 검증은 Count 5,000을 사용한다. PIE의 **Play As Listen Server**에서 **Number of Players = 4**로 실행한다.
2. 목록이 채워진 뒤 `ac.Mass.Dump`로 서버의 `Replicated`와 연결별 `Items`를 확인한다. 이 맵에서 다른 복제용 Mass 개체가 없고 주변에 대상이 충분하면 서버 5,000개와 원격 3명 각각 1,000개다. 전용 서버에 4명이 접속하면 원격 목록은 4개다.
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
