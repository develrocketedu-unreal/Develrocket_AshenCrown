"""Slate 작업과 직접 실행에서 공유하는 입력 검사, 진행 상황 및 로컬 베이크 캐시"""
import hashlib
import json
import math
import re
import time
from pathlib import Path

import unreal as ue

ROOT = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "MassBuilder"
CONTENT = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_content_dir()))
_job = None
_cache = None
_outputs = []


def package(path):
    # 오브젝트 이름, 상대 경로, 외부 파일 명령 인수와 프로젝트 패키지 경로의 혼용 방지
    if not isinstance(path, str) or not re.fullmatch(r"/Game(?:/[\w-]+)+", path):
        raise ValueError(f"/Game 아래의 저장된 에셋 또는 폴더 경로가 필요합니다. {path}")
    return path


def options(parser):
    global _job
    parser.add_argument("--job", help="Saved/MassBuilder 아래의 Slate 작업 ID")
    parser.add_argument("--check", action="store_true", help="출력 에셋을 생성하지 않고 사전 검사")
    parser.add_argument("--reuse", action="store_true", help="입력과 결과가 일치하면 이전 생성본 재사용")
    args = parser.parse_args()
    if args.job:
        if not re.fullmatch(r"[a-fA-F0-9]{32}", args.job):
            raise ValueError("작업 ID 형식 오류")
        _job = ROOT / args.job
        params = json.loads((_job / "input.json").read_text(encoding="utf-8-sig"))
        for key, value in params.items():
            if key == "job" or key not in vars(args):
                raise ValueError(f"지원하지 않는 작업 항목 {key}")
            setattr(args, key, value)
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{0,62}", args.name):
        raise ValueError("영문자로 시작하는 63자 이하의 출력 이름이 필요합니다.")
    package(args.config)
    if hasattr(args, "folder"):
        args.folder = package(args.folder.rstrip("/"))
    return args


def status(message, progress=0., state="Running"):
    ue.log(f"AC_BAKE {state} {progress:.3f} {message}")
    if _job:
        # 에디터에서 파일을 읽는 중에도 불완전한 JSON을 보지 않도록 교체 저장
        payload = dict(message=message, progress=progress, state=state, assets=_outputs)
        tmp = _job / "status.tmp"
        tmp.write_text(json.dumps(payload, ensure_ascii=False), encoding="utf-8")
        # Windows에서 에디터가 직전 상태 파일을 읽고 있으면 짧은 간격으로 교체 재시도
        for retry in range(6):
            try:
                tmp.replace(_job / "status.json")
                break
            except PermissionError:
                if retry == 5:
                    raise
                time.sleep(.025)


def run(build):
    try:
        build()
    except Exception as error:
        status(str(error), state="Failed")
        raise


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def assets_digest(paths, optional=()):
    # 저장 파일과 외부 벌크 데이터까지 비교하여 부분 생성본이나 수정된 생성본 재사용 방지
    values = {}
    for key in sorted(set(paths)):
        file = (CONTENT / package(key)[6:]).with_suffix(".uasset")
        if not file.is_file():
            # 재배치된 원본에서 남아 있는 간접 소프트 참조는 부재 상태까지 키에 반영
            if key in optional:
                values[key] = "missing"
                continue
            raise FileNotFoundError(f"저장된 패키지 없음 {key}")
        for suffix in (".uasset", ".ubulk", ".uexp"):
            part = file.with_suffix(suffix)
            if part.is_file():
                values[key + suffix] = digest(part)
    return values


def fingerprint(args, inputs, script):
    registry = ue.AssetRegistryHelpers.get_asset_registry()
    registry.wait_for_completion()
    dependencies = ue.AssetRegistryDependencyOptions(include_hard_package_references=True,
                                                     include_soft_package_references=True)
    pending, packages = list(inputs), set()
    while pending:
        path = pending.pop()
        if path in packages or not path.startswith("/Game/"):
            continue
        packages.add(path)
        pending.extend(str(v) for v in (registry.get_dependencies(path, dependencies) or []))
    settings = {k: v for k, v in vars(args).items() if k not in ("check", "job", "reuse")}
    data = [settings, assets_digest(packages, packages.difference(inputs)), digest(Path(script)), digest(Path(__file__)),
            ue.SystemLibrary.get_engine_version()]
    return hashlib.sha256(json.dumps(data, sort_keys=True).encode()).hexdigest()


def begin(args, inputs, outputs, summary, script):
    global _outputs, _cache
    _outputs = [package(path) for path in outputs]
    if len(set(path.lower() for path in _outputs)) != len(_outputs):
        raise ValueError("출력 패키지가 서로 겹칩니다.")
    status(summary, 0.04)
    if args.reuse:
        _cache = ROOT / "Cache" / (fingerprint(args, inputs, script) + ".json")
        if _cache.exists():
            try:
                if json.loads(_cache.read_text(encoding="utf-8")) == assets_digest(_outputs):
                    status("동일한 입력과 생성 결과 확인 · " + summary, 1., "Cached")
                    return False
            except (ValueError, OSError):
                pass
    for path in _outputs:
        if (ue.EditorAssetLibrary.does_asset_exist(path)
                or (CONTENT / path[6:]).with_suffix(".uasset").exists()):
            raise FileExistsError(f"기존 에셋 보호 · 새 이름을 지정하세요. {path}")
    if args.check:
        status("검사 완료 · " + summary, 1., "Checked")
        return False
    return True


def complete(config):
    if _cache:
        _cache.parent.mkdir(parents=True, exist_ok=True)
        _cache.write_text(json.dumps(assets_digest(_outputs), sort_keys=True), encoding="utf-8")
    status(f"생성 완료 · {config}", 1., "Done")


def layout(keys, poses, ends, side, tile):
    # 각 포즈당 수평 16방향과 고도 8단계. 한 페이지씩 처리하여 CPU 측 캡처 버퍼 재사용
    if side not in (1024, 2048, 4096) or tile not in (32, 48, 64):
        raise ValueError("아틀라스는 1024/2048/4096, 타일은 32/48/64 중 하나여야 합니다.")
    if not 1 <= len(keys) <= 255 or len(poses) != len(keys) or len(ends) != len(keys):
        raise ValueError("동작은 1~255개이며 키, 포즈 수, 종료 방식이 각각 필요합니다.")
    if any(not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]{0,62}", k) or k.lower() == "none" for k in keys):
        raise ValueError("동작 키는 영문자로 시작하는 영문·숫자·밑줄 63자 이하입니다. None은 예약어입니다.")
    if len({k.lower() for k in keys}) != len(keys):
        raise ValueError("대소문자를 무시할 때 중복된 동작 키가 있습니다.")
    if any(e not in ("Once", "Loop", "Hold") for e in ends):
        raise ValueError("종료 방식은 Once, Loop, Hold 중 하나여야 합니다.")
    if any(type(n) is not int or not 2 <= n <= 255 for n in poses):
        raise ValueError("개별 동작의 캡처 포즈 수는 2~255 사이입니다.")
    across = side // (16 * tile)
    capacity = across * (side // (8 * tile))
    pages = math.ceil(sum(poses) / capacity)
    if pages > 16 or pages * side * side > 8 * 4096 * 4096:
        raise ValueError(f"아틀라스 예산 초과 · {pages}장 필요. 포즈 수나 타일 크기를 줄이세요.")
    return across, capacity, pages
