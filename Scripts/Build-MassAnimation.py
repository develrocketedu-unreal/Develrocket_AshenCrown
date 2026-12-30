"""UE 5.9 에디터 명령릿을 이용한 근거리 정점 애니메이션과 원거리 임포스터 일괄 생성

에디터 빌드 후 프로젝트 루트에서 실행, --showcase 생략 시 이동 속도 기반 동작 선택
UnrealEditor-Cmd.exe Project_AshenCrown.uproject -run=pythonscript -EnablePlugins=AnimToTexture
    -AllowCommandletRendering -RenderOffscreen -unattended -nop4
    -script="Scripts/Build-MassAnimation.py --name Manny --showcase"

기존 에셋 보존을 위해 재생성 시 --name MannyV2처럼 새 이름 지정
생성한 설정을 스포너의 Entity Types에 연결
메시와 같은 스켈레톤의 30fps 시퀀스와 --keys, --poses, --ends 목록을 동일한 순서로 지정
기본 네 동작은 키·포즈 수·종료 정책 생략 가능. --check로 사전 검사, --reuse로 동일 결과 재사용
다른 모델 사용 시 --mesh, --clips, --master, --instances를 함께 변경
WPO가 비어 있는 단일 마스터 재질과 해당 재질을 직접 상속한 슬롯 순서별 인스턴스 사용
--config에는 근거리 메시와 원거리 평면의 LOD 구간이 이어지는 Mass 설정 지정
"""
import argparse
import math
import struct
import uuid
import sys
from pathlib import Path

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ACMassBake as bake

ASSETS = u.EditorAssetLibrary
TOOLS = u.AssetToolsHelpers.get_asset_tools()
MATERIALS = u.MaterialEditingLibrary
RENDER = u.RenderingLibrary
SOURCE = "/Game/Developers/m00nhyunw00/Characters/Mannequins"
MASS = "/Game/Developers/dnj45/Mass"
DEFAULT_CLIPS = [
    "Unarmed/MM_Idle",
    "Unarmed/Walk/MF_Unarmed_Walk_Fwd",
    "Unarmed/Jog/MF_Unarmed_Jog_Fwd",
    "Unarmed/Attack/MM_Attack_01",
]
# 포즈별 블록 내 시점 배열과 블록 순서를 캡처 코드와 재생 셰이더에서 공유
COLS, ROWS, MID = 16, 8, 3
DEFAULT_KEYS = ("Idle", "Walk", "Jog", "Attack")
DEFAULT_POSES = (6, 14, 18, 12)
FPS = 30
# 캡처·셰이더 검증 실패 시 부분 결과가 Content에 남지 않도록 저장 순서만 예약
PENDING = []
CAPTURE_ID = uuid.uuid4().hex


def options():
    command = u.SystemLibrary.get_command_line().lower()
    if ("-run=pythonscript" not in command or "-allowcommandletrendering" not in command
            or "-nullrhi" in command or not hasattr(u, "AnimToTextureBPLibrary")):
        raise RuntimeError("렌더링을 허용한 PythonScript 명령릿과 AnimToTexture가 필요합니다.")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--name", default="Manny")
    parser.add_argument("--folder", default=MASS + "/Animated")
    parser.add_argument("--config", default=MASS + "/Config/DA_Mass_Manny")
    parser.add_argument("--mesh", default=SOURCE + "/Meshes/SKM_Manny_Simple")
    parser.add_argument("--lod", type=int, default=2)
    parser.add_argument("--clips", nargs="+", default=[SOURCE + "/Anims/" + clip for clip in DEFAULT_CLIPS])
    parser.add_argument("--master", default=MASS + "/Manny/M_Manny_Mass")
    parser.add_argument("--instances", nargs="+", default=[MASS + f"/Manny/MI_Manny_Mass_0{i}" for i in (1, 2)])
    parser.add_argument("--diameter", type=float, default=304.0)
    parser.add_argument("--center-z", type=float, default=86.0)
    parser.add_argument("--showcase", action="store_true")
    parser.add_argument("--keys", nargs="+")
    parser.add_argument("--poses", type=int, nargs="+")
    parser.add_argument("--ends", nargs="+")
    parser.add_argument("--side", type=int, default=4096)
    parser.add_argument("--tile", type=int, default=48)
    args = bake.options(parser)
    if args.lod < 0 or not math.isfinite(args.center_z) or not 0 < args.diameter <= 10000:
        raise ValueError("캡처 중심, 크기 또는 LOD 번호가 잘못됐습니다.")
    if not args.clips or not args.instances:
        raise ValueError("애니메이션과 재질 슬롯이 각각 하나 이상 필요합니다.")
    if args.keys is None:
        args.keys = [DEFAULT_KEYS[i] if i < 4 else f"Action{i + 1}" for i in range(len(args.clips))]
    if len(args.keys) != len(args.clips):
        raise ValueError("애니메이션과 키의 개수가 다릅니다.")
    defaults = dict(zip((k.lower() for k in DEFAULT_KEYS), DEFAULT_POSES))
    if args.poses is None:
        args.poses = [defaults.get(k.lower(), 12) for k in args.keys]
    if args.ends is None:
        args.ends = ["Loop" if k.lower() in ("idle", "walk", "jog") else "Once" for k in args.keys]
    args.across, args.capacity, args.pages = bake.layout(args.keys, args.poses, args.ends, args.side, args.tile)
    for asset in [args.mesh, args.master, *args.clips, *args.instances]:
        bake.package(asset)
    return args


def log(message):
    u.log("AC_ANIM " + str(message))


def world():
    return u.get_editor_subsystem(u.UnrealEditorSubsystem).get_editor_world()


def finish():
    u.SystemLibrary.execute_console_command(world(), "Editor.AsyncAssetCompilationFinishAll")


def get(obj, name):
    return obj.get_editor_property(name)


def set_fields(obj, **fields):
    for name, value in fields.items():
        obj.set_editor_property(name, value)
    return obj


def require(path, kind):
    obj = u.load_asset(path)
    if not isinstance(obj, kind):
        raise ValueError(f"{path} 에셋이 없거나 {kind.__name__} 형식이 아닙니다.")
    return obj


def save(asset):
    PENDING.append(asset)


def commit_results():
    # 설정은 의존 에셋의 저장이 모두 끝난 뒤 마지막으로 기록
    for asset in PENDING:
        if not ASSETS.save_loaded_asset(asset, only_if_is_dirty=False):
            raise RuntimeError(f"{asset.get_path_name()} 저장 실패")


def outputs(args):
    name = args.name
    folder = args.folder + "/"
    paths = {
        "mesh": folder + f"SM_{name}_VAT",
        "pos": folder + f"T_{name}_VAT_Pos",
        "normal": folder + f"T_{name}_VAT_Normals",
        "near": folder + f"M_{name}_VAT",
        "far": folder + f"M_{name}_Flipbook",
        "color": folder + f"T_{name}_Flipbook_ColorMask",
        "atlas": folder + f"T_{name}_Flipbook_Normals",
        "config": args.folder.rsplit("/", 1)[0] + f"/Config/DA_Mass_{name}_Animated",
    }
    for i in range(len(args.instances)):
        paths[i] = folder + f"MI_{name}_VAT_{i + 1:02d}"
    if args.pages > 1:
        for i in range(args.pages):
            for key in ("color", "atlas"):
                paths[key, i] = paths[key] + f"_P{i + 1:02d}"
    return paths


def create(path, kind, factory):
    folder, name = path.rsplit("/", 1)
    obj = TOOLS.create_asset(name, folder, kind, factory)
    if not obj:
        raise RuntimeError(f"{path} 생성 실패")
    return obj


def duplicate(path, dest):
    obj = ASSETS.duplicate_asset(path, dest)
    if not obj or not obj.get_path_name().startswith(dest + "."):
        raise RuntimeError(f"{dest} 복사 실패")
    return obj


def create_vat(args, paths, skeleton, clips, counts):
    lib = u.AnimToTextureBPLibrary
    sm = lib.convert_skeletal_mesh_to_static_mesh(skeleton, paths["mesh"], args.lod)
    finish()
    if not sm or sm.get_num_sections(0) != len(args.instances):
        raise ValueError("선택한 LOD의 메시 섹션과 재질 슬롯 수를 확인하세요.")
    # 원본 재질용 UV0와 정점 인덱스용 UV1을 보존하기 위해 라이트맵 UV 자동 생성 비활성화
    if not lib.set_light_map_index(sm, 0, 2, False):
        raise RuntimeError("라이트맵 UV 채널 지정 실패")
    finish()
    pos = create(paths["pos"], u.Texture2D, u.Texture2DFactoryNew())
    normals = create(paths["normal"], u.Texture2D, u.Texture2DFactoryNew())
    # 반복 동작만 중복된 끝 프레임을 제외하고 단발·유지 동작은 마지막 원본 키까지 포함
    entries = [
        u.AnimToTextureAnimSequenceInfo(anim_sequence=clip, enabled=True, use_custom_range=True,
                                        start_frame=0, end_frame=count - 1)
        for clip, count in zip(clips, counts)
    ]
    # 런타임에 변환 플러그인이 필요하지 않도록 임시 데이터 에셋으로만 변환 설정 전달
    data = set_fields(
        u.AnimToTextureDataAsset(), skeletal_mesh=skeleton, static_mesh=sm,
        skeletal_lod_index=args.lod, static_lod_index=0, uv_channel=1, sample_rate=FPS,
        mode=u.AnimToTextureMode.VERTEX, precision=u.AnimToTexturePrecision.SIXTEEN_BITS,
        max_width=args.vat_width, max_height=4096, enforce_power_of_two=True, num_driver_triangles=1,
        vertex_position_texture=pos, vertex_normal_texture=normals, anim_sequences=entries,
    )
    locks = [get(clip, "force_root_lock") for clip in clips]
    try:
        # Mass의 위치 갱신과 중복되지 않도록 변환 중에만 원본 시퀀스의 루트 이동 고정
        for clip in clips:
            set_fields(clip, force_root_lock=True)
        if not lib.animation_to_texture(data) or get(data, "num_frames") != sum(counts):
            raise RuntimeError("VAT 변환 실패. 원본 LOD와 텍스처 수용량을 확인하세요.")
    finally:
        for clip, locked in zip(clips, locks):
            set_fields(clip, force_root_lock=locked)
    finish()
    # 바인드 포즈에 따른 잘못된 차폐를 막기 위해 생성 메시에서만 정적 조명 데이터와 레이 트레이싱 비활성화
    editor = u.get_default_object(u.StaticMeshEditorSubsystem)
    settings = editor.get_lod_build_settings(sm, 0)
    set_fields(settings, max_lumen_mesh_cards=0, distance_field_resolution_scale=0.0)
    set_fields(sm, support_ray_tracing=False)
    editor.set_lod_build_settings(sm, 0, settings)
    finish()
    log(f"VAT {counts}, {sm.get_num_triangles(0)} triangles")
    save(pos)
    save(normals)
    return sm, data, pos, normals


class Graph:
    """에셋 저장 전 재질 노드 연결과 셰이더 컴파일 오류 검사를 위한 도우미"""

    def __init__(self, mat):
        self.mat = mat

    def node(self, kind, x, y, **fields):
        cls = getattr(u, "MaterialExpression" + kind)
        node = MATERIALS.create_material_expression(self.mat, cls, x, y)
        return set_fields(node, **fields)

    def link(self, src, dest, inp="", pin=""):
        if not MATERIALS.connect_material_expressions(src, pin, dest, inp):
            raise ValueError((src.get_name(), pin, dest.get_name(), inp))
        return dest

    def world_vector(self, src, x, y, pin=""):
        node = self.node("Transform", x, y,
                         transform_source_type=u.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                         transform_type=u.MaterialVectorCoordTransform.TRANSFORM_WORLD)
        return self.link(src, node, pin=pin)

    def output(self, node, key, pin=""):
        if not MATERIALS.connect_material_property(node, pin, getattr(u.MaterialProperty, "MP_" + key)):
            raise ValueError(key)

    def custom(self, x, y, title, code, inputs, extra):
        node = self.node(
            "Custom", x, y, description=title, code=code, output_type=u.CustomMaterialOutputType.CMOT_FLOAT3,
            inputs=[set_fields(u.CustomInput(), input_name=key) for key in inputs],
            additional_outputs=[set_fields(u.CustomOutput(), output_name=key, output_type=t) for key, t in extra.items()],
        )
        for key, src in inputs.items():
            self.link(src, node, key)
        return node

    def animation(self, x, y):
        # 단독 메시 캡처 시 ISM 사용자 데이터를 대신할 미리 보기 파라미터 사용
        data = {}
        for i, key in enumerate(("Clip", "Phase")):
            default = self.node("ScalarParameter", x, y + i * 235, parameter_name="Preview" + key, default_value=0.0)
            data[key] = self.link(default, self.node("PerInstanceCustomData", x + 260, y + i * 235, data_index=i))
        return data

    def check(self):
        MATERIALS.set_base_material_usage(self.mat, u.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
        errors = MATERIALS.recompile_material(self.mat)
        finish()
        if errors or MATERIALS.get_material_error_expressions(self.mat):
            raise RuntimeError(f"{self.mat.get_name()} 컴파일 실패 {errors}")


def with_frames(shader, counts, ends):
    # 재질에 필요한 클립별 상수만 생성하여 동적 배열 길이와 VAT·원거리 시작 오프셋 일치
    starts = [sum(counts[:i]) for i in range(len(counts))]
    n = len(counts)
    header = (f"int clipIndex=clamp((int)round(Clip),0,{n - 1});\n"
              f"const float sizes[{n}]={{" + ",".join(map(str, counts)) + "};\n"
              f"const float starts[{n}]={{" + ",".join(map(str, starts)) + "};\n"
              f"const int loops[{n}]={{" + ",".join("1" if e == "Loop" else "0" for e in ends) + "};\n")
    return header + shader


def near_material(mat, data, pos, normals, counts, ends):
    # UV1에 저장된 텍셀 중심에서 프레임별 행 간격만큼 이동해 인접한 두 포즈 보간
    graph = Graph(mat)
    shader = """
float frames=sizes[clipIndex];
float t=saturate(Phase)*(loops[clipIndex]!=0 ? frames : frames-1);
float f0=min(floor(t),frames-1);
// 공격은 끝 포즈를 유지하고 반복 동작만 첫 프레임으로 연결
float f1=(f0+1<frames)?f0+1:((loops[clipIndex]!=0)?0:f0);
float2 uv0=IndexUV+float2(0,(starts[clipIndex]+f0)*STRIDE);
float2 uv1=IndexUV+float2(0,(starts[clipIndex]+f1)*STRIDE);
float3 n0=Texture2DSampleLevel(Normals,NormalsSampler,uv0,0).rgb;
float3 n1=Texture2DSampleLevel(Normals,NormalsSampler,uv1,0).rgb;
PoseNormal=lerp(n0,n1,frac(t))*2.0-1.0;
float3 a=Texture2DSampleLevel(Positions,PositionsSampler,uv0,0).rgb;
float3 b=Texture2DSampleLevel(Positions,PositionsSampler,uv1,0).rgb;
return float3(MINIMUM)+float3(SPAN)*lerp(a,b,frac(t));
"""
    origin = get(data, "vertex_min_b_box")
    extent = get(data, "vertex_size_b_box")
    mins, spans = (origin.x, origin.y, origin.z), (extent.x, extent.y, extent.z)
    shader = with_frames(shader, counts, ends)
    for key, values in (("MINIMUM", mins), ("SPAN", spans)):
        shader = shader.replace(key, ",".join(f"{value:.8f}" for value in values))
    stride = get(data, "vertex_rows_per_frame") / pos.blueprint_get_size_y()
    shader = shader.replace("STRIDE", f"{stride:.12f}")
    images = {
        key: graph.node("TextureObject", -1920, 1720 + i * 285, texture=tex,
                        sampler_type=u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        for i, (key, tex) in enumerate((("Positions", pos), ("Normals", normals)))
    }
    uv = graph.node("TextureCoordinate", -1830, 1520, coordinate_index=1)
    sample = graph.custom(-1360, 1250, "AC | Pose from VAT", shader,
                          dict(IndexUV=uv, **images, **graph.animation(-2180, 1040)),
                          {"PoseNormal": u.CustomMaterialOutputType.CMOT_FLOAT3})
    graph.output(graph.world_vector(sample, -620, 1230, "return"), "WORLD_POSITION_OFFSET")
    norm = graph.world_vector(sample, -930, 1530, "PoseNormal")
    interp = graph.link(norm, graph.node("VertexInterpolator", -640, 1530))
    graph.output(graph.link(interp, graph.node("Normalize", -340, 1530)), "NORMAL")
    limit = max(abs(x) for x in (*mins, *(a + b for a, b in zip(mins, spans))))
    set_fields(mat, tangent_space_normal=False, max_world_position_offset_displacement=limit + 5)
    graph.check()


def import_atlas(path, pixels, side):
    # 재임포트용 원본은 Saved에 보관하고 게임에서는 Content의 텍스처만 참조
    folder, name = path.rsplit("/", 1)
    directory = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "MassAnimation" / CAPTURE_ID
    directory.mkdir(parents=True, exist_ok=True)
    filename = directory / (name + ".tga")
    header = struct.pack("<BBB5xHHHHBB", 0, 0, 2, 0, 0, side, side, 32, 0x28)
    with filename.open("xb") as stream:
        stream.write(header)
        stream.write(pixels)
    task = set_fields(u.AssetImportTask(), automated=True, save=False, replace_existing=False,
                      filename=str(filename), destination_path=folder, destination_name=name, factory=u.TextureFactory())
    TOOLS.import_asset_tasks([task])
    tex, = task.get_objects()
    set_fields(tex, srgb=False, compression_settings=u.TextureCompressionSettings.TC_BC7,
               mip_gen_settings=u.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE, virtual_texture_streaming=False)
    finish()
    if (tex.blueprint_get_size_x(), tex.blueprint_get_size_y()) != (side, side):
        raise RuntimeError("프레임 아틀라스 크기 오류")
    save(tex)
    return tex


def views(center, distance):
    for y in range(ROWS):
        pitch = 90 * (y - MID) / (MID if y < MID else ROWS - 1 - MID)
        for x in range(COLS):
            rot = u.Rotator(pitch=-pitch, yaw=180 + 360 * x / COLS)
            yield x, y, center - rot.get_forward_vector() * distance, rot


def byte(value):
    return max(0, min(255, round(255 * value)))


def atlas_texture(path, pages, side):
    if len(pages) == 1:
        return pages[0]
    # Texture2DArray로 여러 페이지를 묶어 포즈 수가 늘어도 색상과 노멀 두 번만 샘플링
    texture = create(path, u.Texture2DArray, u.Texture2DArrayFactory())
    set_fields(texture, source_textures=pages, srgb=False, compression_settings=u.TextureCompressionSettings.TC_BC7,
               mip_gen_settings=u.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    finish()
    size = texture.blueprint_get_built_texture_size()
    if (size.x, size.y, size.z) != (side, side, len(pages)):
        raise RuntimeError(f"텍스처 배열의 크기 또는 페이지 수 불일치 {path}")
    save(texture)
    return texture


def capture_poses(sm, paths, center, args):
    diameter, tile, side = args.diameter, args.tile, args.side
    colors, normals_pages = [], []
    total = sum(args.poses)
    actors = u.get_editor_subsystem(u.EditorActorSubsystem)
    actor = actors.spawn_actor_from_class(u.StaticMeshActor, u.Vector(), transient=True)
    mesh = actor.static_mesh_component
    mesh.set_mobility(u.ComponentMobility.MOVABLE)
    mesh.set_static_mesh(sm)
    instances = [mesh.create_dynamic_material_instance(i) for i in range(sm.get_num_sections(0))]
    eye = actors.spawn_actor_from_class(u.SceneCapture2D, u.Vector(), transient=True)
    rt = RENDER.create_render_target2d(world(), tile, tile, u.TextureRenderTargetFormat.RTF_RGBA16F)
    camera = set_fields(
        eye.capture_component2d, capture_every_frame=False, capture_on_movement=False,
        projection_type=u.CameraProjectionMode.ORTHOGRAPHIC, ortho_width=diameter, texture_target=rt,
        primitive_render_mode=u.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST,
    )
    camera.show_only_actor_components(actor)
    finish()

    def read(source):
        set_fields(camera, capture_source=source)
        camera.capture_scene()
        return RENDER.read_render_target_raw(world(), rt, False)

    distance = 2 * diameter
    directions = list(views(center, distance))
    try:
        # 동작별 포즈를 일정한 재생 비율로 추출해 동일한 시점 순서로 배치
        for clip, count in enumerate(args.poses):
            signatures = set()
            for j in range(count):
                index = sum(args.poses[:clip]) + j
                page, slot = divmod(index, args.capacity)
                if slot == 0:
                    color = bytearray(side * side * 4)
                    normal = bytearray((128, 128, 128, 255)) * (side * side)
                # 반복 시 경계의 중복 포즈를 생략하고 단발·유지 시 마지막 원본 포즈까지 캡처
                phase = j / (count if args.ends[clip] == "Loop" else count - 1)
                for instance in instances:
                    instance.set_scalar_parameter_value("PreviewClip", clip)
                    instance.set_scalar_parameter_value("PreviewPhase", phase)
                ox = slot % args.across * COLS * tile
                oy = slot // args.across * ROWS * tile
                shape = []
                for x, y, loc, rot in directions:
                    eye.set_actor_location_and_rotation(loc, rot, False, True)
                    depth = read(u.SceneCaptureSource.SCS_SCENE_DEPTH)
                    base = read(u.SceneCaptureSource.SCS_BASE_COLOR)
                    normals = read(u.SceneCaptureSource.SCS_NORMAL)
                    coverage = 0
                    # 깊이로 배경을 거르고 타일 가장자리에 닿는 실루엣은 캡처 잘림으로 판정
                    for k, pixel in enumerate(depth):
                        if not 0 < pixel.r < distance + diameter:
                            continue
                        dx, dy = k % tile, k // tile
                        if dx in (0, tile - 1) or dy in (0, tile - 1):
                            raise RuntimeError(f"{args.keys[clip]} {j+1}/{count}포즈 경계 잘림. --diameter 또는 --center-z를 조절하세요.")
                        offset = 4 * ((oy + y * tile + dy) * side + ox + x * tile + dx)
                        c, n = base[k], normals[k]
                        color[offset:offset + 4] = bytes((byte(c.b), byte(c.g), byte(c.r), 255))
                        normal[offset:offset + 4] = bytes((byte(.5 + .5*n.b), byte(.5 + .5*n.g), byte(.5 + .5*n.r), 255))
                        coverage += 1
                    if not coverage:
                        raise RuntimeError(f"포즈 {index+1} 방향 {x}, {y} 캡처가 비었습니다.")
                    shape.append(coverage)
                signatures.add(tuple(shape))
                bake.status(f"포즈 {index+1}/{total} · {args.keys[clip]} · 페이지 {page+1}/{args.pages}",
                            0.18 + 0.70 * (index + 1) / total)
                if slot + 1 == args.capacity or index + 1 == total:
                    def output(key):
                        return paths[key, page] if args.pages > 1 else paths[key]
                    colors.append(import_atlas(output("color"), color, side))
                    normals_pages.append(import_atlas(output("atlas"), normal, side))
                    del color, normal
            # 모든 포즈의 방향별 면적이 같으면 정점 변형이 반영되지 않았을 가능성 검사
            if len(signatures) < 2:
                u.log_warning(f"동작 {args.keys[clip]}의 실루엣 변화가 없습니다. 정지 동작이 아니라면 WPO를 확인하세요.")
    finally:
        set_fields(camera, texture_target=None)
        actors.destroy_actor(eye)
        actors.destroy_actor(actor)
        RENDER.release_render_target2d(rt)
    return atlas_texture(paths["color"], colors, side), atlas_texture(paths["atlas"], normals_pages, side)


def far_material(mat, color, normals, args):
    diameter = args.diameter
    set_fields(mat, blend_mode=u.BlendMode.BLEND_MASKED, two_sided=False, tangent_space_normal=False,
               opacity_mask_clip_value=.46, max_world_position_offset_displacement=diameter * 1.8)
    graph = Graph(mat)
    space = u.MaterialPositionTransformSource
    eye = graph.link(graph.node("CameraPositionWS", -2680, -400),
                     graph.node("TransformPosition", -2380, -400,
                                transform_source_type=space.TRANSFORMPOSSOURCE_WORLD,
                                transform_type=space.TRANSFORMPOSSOURCE_INSTANCE))
    vert = graph.node("LocalPosition", -2300, -140, local_origin=u.LocalPositionOrigin.INSTANCE,
                      included_offsets=u.PositionIncludedOffsets.EXCLUDE_OFFSETS)
    uv = graph.node("TextureCoordinate", -2300, 100)
    # 정점 단계에서 시점과 포즈를 결정하고 픽셀 단계에서는 색상과 법선만 샘플링
    shader = """
float d=max(length(EyeOS),0.0001);
float3 v=EyeOS/d;
float az=dot(v.xy,v.xy)<1e-8 ? 0 : atan2(v.y,v.x);
float lat=asin(clamp(v.z,-1,1))*(2.0/3.14159265);
float x=round(frac(az*(0.5/3.14159265))*COLS);
float y=round(MID+lat*(lat<0?MID:ROWS-1-MID));
float2 cell=float2(x>=COLS?0:x,clamp(y,0,ROWS-1));
float yaw=cell.x*(6.28318531/COLS);
float pitch=(cell.y-MID)*(1.57079633/(cell.y<MID?MID:ROWS-1-MID));
float sy,cy,sp,cp;
sincos(yaw,sy,cy);
sincos(pitch,sp,cp);
float3 right=float3(sy,-cy,0);
float3 up=float3(-cy*sp,-sy*sp,cp);

float n=sizes[clipIndex];
float t=saturate(Phase);
float frame=starts[clipIndex]+min(n-1,loops[clipIndex]!=0 ? floor(t*n) : round(t*(n-1)));
float page=floor(frame/CAPACITY);
float slot=frame-page*CAPACITY;
float2 block=float2(fmod(slot,BLOCKS),floor(slot/BLOCKS));
float2 local=(UV-0.5)*0.97;
float2 coords=(block*float2(COLS,ROWS)+cell+0.5+local)*SCALE;
AtlasUV=COORDS;
float3 corner=100.0*(local.x*right-local.y*up);
return lerp(corner,EyeOS,min(0.25,38.0/d))-VertexOS;
"""
    for key, value in (("COLS", COLS), ("ROWS", ROWS), ("MID", MID), ("BLOCKS", args.across),
                       ("SCALE", args.tile / args.side), ("CAPACITY", args.capacity)):
        shader = shader.replace(key, str(float(value)))
    shader = shader.replace("COORDS", "float3(coords,page)" if args.pages > 1 else "coords")
    channels = u.CustomMaterialOutputType
    offset = graph.custom(-1740, -80, "AC | Animated impostor", with_frames(shader, args.poses, args.ends),
                          dict(EyeOS=eye, VertexOS=vert, UV=uv, **graph.animation(-2670, 315)),
                          {"AtlasUV": channels.CMOT_FLOAT3 if args.pages > 1 else channels.CMOT_FLOAT2})
    graph.output(graph.world_vector(offset, -350, 540, "return"), "WORLD_POSITION_OFFSET")
    coords = graph.link(offset, graph.node("VertexInterpolator", -1420, -380), pin="AtlasUV")

    def sample(texture, y):
        node = graph.node("TextureSample", -1100, y, texture=texture,
                          mip_value_mode=u.TextureMipValueMode.TMVM_MIP_BIAS, const_mip_value=-1,
                          sampler_type=u.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
        return graph.link(coords, node, "UVs")

    def decode(title, y, src, formula, alpha=False):
        keys = ["Rgb", "Mask"] if alpha else ["Rgb"]
        node = graph.node("Custom", -760, y, description=title, code=formula,
                          output_type=u.CustomMaterialOutputType.CMOT_FLOAT3,
                          inputs=[set_fields(u.CustomInput(), input_name=key) for key in keys])
        graph.link(src, node, "Rgb", "RGB")
        if alpha:
            graph.link(src, node, "Mask", "A")
        return node

    rgba = sample(color, -630)
    graph.output(rgba, "OPACITY_MASK", "A")
    graph.output(decode("Unpremultiply", -640, rgba, "return Rgb/max(Mask,0.46);", True), "BASE_COLOR")
    n = decode("Object normal", -170, sample(normals, -100), "return Rgb*2.0-1.0;")
    graph.output(graph.link(graph.world_vector(n, -505, -110), graph.node("Normalize", -210, -110)), "NORMAL")
    graph.check()


def visuals(asset):
    config = get(asset, "config")
    traits = list(get(config, "traits"))
    visuals_found = [t for t in traits if isinstance(t, u.MassMovableVisualizationTrait)]
    if len(visuals_found) != 1:
        raise ValueError("기본 설정에 Movable Visualization Trait이 하나 있어야 합니다.")
    if sum(isinstance(t, u.ACMassAnimationTrait) for t in traits) > 1:
        raise ValueError("AC Mass Animation Trait이 중복된 설정입니다.")
    visual = visuals_found[0]
    if not visual.get_path_name().startswith(asset.get_path_name() + ":"):
        raise ValueError("상위 설정에서 상속한 시각화 Trait은 직접 수정할 수 없습니다.")
    desc = get(visual, "static_mesh_instance_desc")
    meshes = get(desc, "meshes")
    if len(meshes) != 2:
        raise ValueError("근거리 메시와 원거리 평면이 있는 기본 설정을 지정하세요. 예시 DA_Mass_Manny")
    near, far = [m.copy() for m in meshes]
    if (get(far, "mesh") != u.load_asset("/Engine/BasicShapes/Plane")
            or get(near, "max_lod_significance") != get(far, "min_lod_significance")):
        raise ValueError("연속된 두 LOD 구간과 원거리 평면이 필요합니다.")
    return config, traits, visual, desc, near, far


def configure(args, paths, sm, mat, lengths, center):
    # 원본 복제 설정과 LOD 경계는 유지하고 새 설정에만 메시와 애니메이션 Trait 연결
    asset = duplicate(args.config, paths["config"])
    config, traits, visual, desc, near, far = visuals(asset)
    set_fields(near, mesh=sm, material_overrides=[], ism_component_class=u.InstancedStaticMeshComponent)
    scale = u.Vector(*([args.diameter / 100] * 3))
    plane = u.Transform(location=center, scale=scale) * get(near, "local_transform")
    set_fields(far, local_transform=plane, material_overrides=[mat],
               ism_component_class=u.ACMassImpostorComponent)
    set_fields(desc, meshes=[near, far])
    set_fields(visual, static_mesh_instance_desc=desc)
    if not any(isinstance(t, u.ACMassAnimationTrait) for t in traits):
        traits.append(u.new_object(u.ACMassAnimationTrait, outer=asset))
        set_fields(config, traits=traits)
        set_fields(asset, config=config)
    trait, = [t for t in get(get(asset, "config"), "traits") if isinstance(t, u.ACMassAnimationTrait)]
    # 검증된 키만 직렬화하여 클립 순서, 종료 방식과 재생 시간을 서버와 원격 월드에서 공유
    settings = get(trait, "settings")
    mode = "Showcase" if args.showcase else "BySpeed"
    rows = [f'(Key="{key}",Seconds={seconds:.9f},End={end})'
            for key, seconds, end in zip(args.keys, lengths, args.ends)]
    settings.import_text(f'(Mode={mode},Clips=({",".join(rows)}))')
    clips = get(settings, "clips")
    if len(clips) != len(rows) or any(str(get(c, "key")).lower() != key.lower() for c, key in zip(clips, args.keys)):
        raise RuntimeError("베이크 클립 목록 저장 실패. 에디터 모듈 버전을 확인하세요.")
    set_fields(trait, settings=settings)
    save(asset)
    log(f"Saved {asset.get_path_name()} {settings.export_text()}")


def build():
    args = options()
    if not u.get_editor_subsystem(u.LevelEditorSubsystem).load_level("/Engine/Maps/Entry"):
        raise RuntimeError("캡처용 레벨을 열 수 없습니다.")
    paths = outputs(args)
    visuals(require(args.config, u.MassEntityConfigAsset))
    mesh = require(args.mesh, u.SkeletalMesh)
    clips = [require(path, u.AnimSequence) for path in args.clips]
    master = require(args.master, u.Material)
    instances = [require(path, u.MaterialInstanceConstant) for path in args.instances]
    finish()
    editor = u.get_editor_subsystem(u.SkeletalMeshEditorSubsystem)
    if args.lod >= editor.get_lod_count(mesh) or editor.get_num_sections(mesh, args.lod) != len(instances):
        raise ValueError("선택한 LOD 번호와 해당 LOD의 재질 슬롯 개수를 확인하세요.")
    # 에셋 생성 전 스켈레톤·재질 상속·샘플 간격의 호환성 검사
    if any(get(clip, "skeleton") != get(mesh, "skeleton") for clip in clips):
        raise ValueError("메시와 애니메이션의 스켈레톤이 다릅니다. 먼저 리타겟하세요.")
    if any(get(mi, "parent") != master for mi in instances):
        raise ValueError("모든 인스턴스의 직접 부모가 --master와 일치해야 합니다.")
    if MATERIALS.get_material_property_input_node(master, u.MaterialProperty.MP_WORLD_POSITION_OFFSET):
        raise ValueError("WPO를 이미 사용하는 재질입니다. 기본 표면 재질을 지정하세요.")
    lengths = [clip.get_play_length() for clip in clips]
    counts = [u.AnimationLibrary.get_num_frames(clip) for clip in clips]
    if any(count < 2 or abs(length * FPS - count) > .01 for length, count in zip(lengths, counts)):
        raise ValueError("모든 시퀀스가 두 프레임 이상이며 30fps여야 합니다.")
    # AnimationLibrary의 프레임 수는 양 끝 키 사이의 간격 수
    counts = [n if end == "Loop" else n + 1 for n, end in zip(counts, args.ends)]
    if any(p > n for p, n in zip(args.poses, counts)):
        raise ValueError("시퀀스 프레임 수보다 많은 포즈가 요청되었습니다.")
    vertices = editor.get_num_verts(mesh, args.lod)
    args.vat_width = next((w for w in (1024, 2048, 4096) if math.ceil(vertices / w) * sum(counts) <= 4096), None)
    if not args.vat_width or vertices < 1:
        raise ValueError("VAT 크기 초과 · 프레임 수가 적은 동작 또는 낮은 정점 수의 LOD를 지정하세요.")
    summary = (f"{len(clips)}동작 · VAT {sum(counts)}프레임 · {sum(args.poses)}포즈 · "
               f"{args.side}×{args.side} {args.pages}장 × 색상·노멀")
    inputs = [args.config, args.mesh, args.master, *args.clips, *args.instances]
    if not bake.begin(args, inputs, paths.values(), summary, __file__):
        return
    bake.status("VAT 변환 · " + summary, 0.1)
    center = u.Vector(0, 0, args.center_z)
    sm, data, pos, normals = create_vat(args, paths, mesh, clips, counts)
    near = duplicate(args.master, paths["near"])
    near_material(near, data, pos, normals, counts, args.ends)
    save(near)
    for i, path in enumerate(args.instances):
        mi = duplicate(path, paths[i])
        MATERIALS.set_material_instance_parent(mi, near)
        MATERIALS.update_material_instance(mi)
        finish()
        save(mi)
        sm.set_material(i, mi)
    finish()
    save(sm)
    color, atlas = capture_poses(sm, paths, center, args)
    far = create(paths["far"], u.Material, u.MaterialFactoryNew())
    bake.status("임포스터 재질 컴파일", 0.93)
    far_material(far, color, atlas, args)
    save(far)
    configure(args, paths, sm, far, lengths, center)
    commit_results()
    bake.complete(paths["config"])


if __name__ == "__main__":
    bake.run(build)
