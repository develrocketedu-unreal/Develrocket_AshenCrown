"""UE 5.9 에디터 명령릿을 이용한 근거리 정점 애니메이션과 원거리 임포스터 일괄 생성

에디터 빌드 후 프로젝트 루트에서 실행, --showcase 생략 시 이동 속도 기반 동작 선택
UnrealEditor-Cmd.exe Project_AshenCrown.uproject -run=pythonscript -EnablePlugins=AnimToTexture
    -AllowCommandletRendering -RenderOffscreen -unattended -nop4
    -script="Scripts/Build-MassAnimation.py --name Manny --showcase"

기존 에셋 보존을 위해 재생성 시 --name MannyV2처럼 새 이름 지정
생성한 설정을 스포너의 Entity Types에 연결
메시와 같은 스켈레톤의 30fps 시퀀스를 대기·걷기·달리기·공격 순으로 지정
다른 모델 사용 시 --mesh, --clips, --master, --instances를 함께 변경
WPO가 비어 있는 단일 마스터 재질과 해당 재질을 직접 상속한 슬롯 순서별 인스턴스 사용
--config에는 근거리 메시와 원거리 평면의 LOD 구간이 이어지는 Mass 설정 지정
"""
import argparse
import math
import re
import struct
from pathlib import Path

import unreal as u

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
COLS, ROWS, MID, TILE = 16, 8, 3, 48
POSES = (6, 14, 18, 12)
FRAMES_X = 5
SIDE = 4096
FPS = 30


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
    parser.add_argument("--clips", nargs=4, default=[SOURCE + "/Anims/" + clip for clip in DEFAULT_CLIPS])
    parser.add_argument("--master", default=MASS + "/Manny/M_Manny_Mass")
    parser.add_argument("--instances", nargs="+", default=[MASS + f"/Manny/MI_Manny_Mass_0{i}" for i in (1, 2)])
    parser.add_argument("--diameter", type=float, default=304.0)
    parser.add_argument("--center-z", type=float, default=86.0)
    parser.add_argument("--showcase", action="store_true")
    args = parser.parse_args()
    args.folder = args.folder.rstrip("/")
    if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", args.name) or not re.fullmatch(r"/Game(/[\w]+)+", args.folder):
        raise ValueError("영문으로 시작하는 이름과 /Game/ 하위 출력 폴더를 지정하세요.")
    if args.lod < 0 or not math.isfinite(args.center_z) or not 0 < args.diameter <= 10000:
        raise ValueError("캡처 중심, 크기 또는 LOD 번호가 잘못됐습니다.")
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
    # 변환을 시작하기 전에 모든 출력 경로의 기존 에셋과 이름 충돌 검사
    for path in paths.values():
        if ASSETS.does_asset_exist(path):
            raise FileExistsError(f"{path} 에셋이 존재합니다. --name으로 새 이름을 지정하세요.")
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
    # 루프 끝에 중복된 첫 프레임을 제외하기 위해 마지막 샘플 인덱스 지정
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
        max_width=1024, max_height=4096, enforce_power_of_two=True, num_driver_triangles=1,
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


def with_frames(shader, counts):
    # 클립별 길이가 다른 두 재질에 같은 방식으로 시작 프레임 오프셋 계산
    starts = [sum(counts[:i]) for i in range(len(counts))]
    return shader.replace("SIZES", ",".join(map(str, counts))).replace("STARTS", ",".join(map(str, starts)))


def near_material(mat, data, pos, normals, counts):
    # UV1에 저장된 텍셀 중심에서 프레임별 행 간격만큼 이동해 인접한 두 포즈 보간
    graph = Graph(mat)
    shader = """
float4 sizes=float4(SIZES);
float4 starts=float4(STARTS);
int clipIndex=clamp((int)round(Clip),0,3);
float frames=sizes[clipIndex];
float t=saturate(Phase)*frames;
float f0=min(floor(t),frames-1);
// 공격은 끝 포즈를 유지하고 반복 동작만 첫 프레임으로 연결
float f1=(f0+1<frames)?f0+1:((clipIndex==3)?f0:0);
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
    shader = with_frames(shader, counts)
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


def import_atlas(path, pixels):
    # 재임포트용 원본은 Saved에 보관하고 게임에서는 Content의 텍스처만 참조
    folder, name = path.rsplit("/", 1)
    directory = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) / "MassAnimation"
    directory.mkdir(parents=True, exist_ok=True)
    filename = directory / (name + ".tga")
    header = struct.pack("<BBB5xHHHHBB", 0, 0, 2, 0, 0, SIDE, SIDE, 32, 0x28)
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
    if (tex.blueprint_get_size_x(), tex.blueprint_get_size_y()) != (SIDE, SIDE):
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


def capture_poses(sm, paths, center, diameter):
    actors = u.get_editor_subsystem(u.EditorActorSubsystem)
    actor = actors.spawn_actor_from_class(u.StaticMeshActor, u.Vector(), transient=True)
    mesh = actor.static_mesh_component
    mesh.set_mobility(u.ComponentMobility.MOVABLE)
    mesh.set_static_mesh(sm)
    instances = [mesh.create_dynamic_material_instance(i) for i in range(sm.get_num_sections(0))]
    eye = actors.spawn_actor_from_class(u.SceneCapture2D, u.Vector(), transient=True)
    rt = RENDER.create_render_target2d(world(), TILE, TILE, u.TextureRenderTargetFormat.RTF_RGBA16F)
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
    color = bytearray(SIDE * SIDE * 4)
    normal = bytearray((128, 128, 128, 255)) * (SIDE * SIDE)
    try:
        # 동작별 포즈를 일정한 재생 비율로 추출해 동일한 시점 순서로 배치
        for clip, count in enumerate(POSES):
            signatures = set()
            for j in range(count):
                index = sum(POSES[:clip]) + j
                for instance in instances:
                    instance.set_scalar_parameter_value("PreviewClip", clip)
                    instance.set_scalar_parameter_value("PreviewPhase", j / count)
                ox = index % FRAMES_X * COLS * TILE
                oy = index // FRAMES_X * ROWS * TILE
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
                        dx, dy = k % TILE, k // TILE
                        if dx in (0, TILE - 1) or dy in (0, TILE - 1):
                            raise RuntimeError(f"포즈 {index} 경계 잘림. --diameter 또는 --center-z를 조절하세요.")
                        offset = 4 * ((oy + y * TILE + dy) * SIDE + ox + x * TILE + dx)
                        c, n = base[k], normals[k]
                        color[offset:offset + 4] = bytes((byte(c.b), byte(c.g), byte(c.r), 255))
                        normal[offset:offset + 4] = bytes((byte(.5 + .5*n.b), byte(.5 + .5*n.g), byte(.5 + .5*n.r), 255))
                        coverage += 1
                    if not coverage:
                        raise RuntimeError(f"포즈 {index} 방향 {x}, {y} 캡처가 비었습니다.")
                    shape.append(coverage)
                signatures.add(tuple(shape))
                log(f"Pose {index + 1}/{sum(POSES)} clip={clip} pixels={min(shape)}..{max(shape)}")
            # 모든 포즈의 방향별 면적이 같으면 정점 변형이 반영되지 않았을 가능성 검사
            if len(signatures) < 2:
                raise RuntimeError(f"동작 {clip}의 실루엣이 바뀌지 않습니다. 원본 클립과 WPO 재질을 확인하세요.")
    finally:
        set_fields(camera, texture_target=None)
        actors.destroy_actor(eye)
        actors.destroy_actor(actor)
        RENDER.release_render_target2d(rt)
    return import_atlas(paths["color"], color), import_atlas(paths["atlas"], normal)


def far_material(mat, color, normals, diameter):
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

float4 sizes=float4(SIZES);
float4 starts=float4(STARTS);
int clipIndex=clamp((int)round(Clip),0,3);
float n=sizes[clipIndex];
float frame=starts[clipIndex]+min(n-1,floor(saturate(Phase)*n));
float2 block=float2(fmod(frame,BLOCKS),floor(frame/BLOCKS));
float2 local=(UV-0.5)*0.97;
AtlasUV=(block*float2(COLS,ROWS)+cell+0.5+local)*SCALE;
float3 corner=100.0*(local.x*right-local.y*up);
return lerp(corner,EyeOS,min(0.25,38.0/d))-VertexOS;
"""
    for key, value in (("COLS", COLS), ("ROWS", ROWS), ("MID", MID), ("BLOCKS", FRAMES_X), ("SCALE", TILE / SIDE)):
        shader = shader.replace(key, str(float(value)))
    offset = graph.custom(-1740, -80, "AC | Animated impostor", with_frames(shader, POSES),
                          dict(EyeOS=eye, VertexOS=vert, UV=uv, **graph.animation(-2670, 315)),
                          {"AtlasUV": u.CustomMaterialOutputType.CMOT_FLOAT2})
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
    visual, = [t for t in traits if isinstance(t, u.MassMovableVisualizationTrait)]
    if not visual.get_path_name().startswith(asset.get_path_name() + ":"):
        raise ValueError("상위 설정에서 상속한 시각화 Trait은 직접 수정할 수 없습니다.")
    desc = get(visual, "static_mesh_instance_desc")
    near, far = [m.copy() for m in get(desc, "meshes")]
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
    # 서버와 표시 월드가 같은 시간 기준을 사용하도록 원본 클립 길이를 초 단위로 저장
    settings = get(trait, "settings")
    settings.import_text("(Mode=Showcase)" if args.showcase else "(Mode=BySpeed)")
    set_fields(settings, duration_seconds=u.Vector4(*lengths))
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
        raise ValueError("30fps 시퀀스 4개가 필요합니다.")
    center = u.Vector(0, 0, args.center_z)
    sm, data, pos, normals = create_vat(args, paths, mesh, clips, counts)
    near = duplicate(args.master, paths["near"])
    near_material(near, data, pos, normals, counts)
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
    color, atlas = capture_poses(sm, paths, center, args.diameter)
    far = create(paths["far"], u.Material, u.MaterialFactoryNew())
    far_material(far, color, atlas, args.diameter)
    save(far)
    configure(args, paths, sm, far, lengths, center)


if __name__ == "__main__":
    build()
