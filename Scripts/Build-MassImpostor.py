"""UE 5.9 PythonScript 명령릿을 이용한 정적 메시의 다각도 임포스터 생성 및 Mass LOD 연결

기본 대상은 DA_Mass_Cube, 다른 대상은 --config /Game/... --name Archer 형태로 지정
에디터에서만 변환하고 게임에서는 생성된 재질과 텍스처 사용
"""
import argparse
import sys
import struct
from pathlib import Path

import unreal as ue

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ACMassBake as bake

ASSETS = ue.EditorAssetLibrary
TOOLS = ue.AssetToolsHelpers.get_asset_tools()
RENDER = ue.RenderingLibrary
GRAPH = ue.MaterialEditingLibrary
FOLDER = "/Game/Mass/Impostors"
OWNER_TAG = "ACMassImpostorSource"
COLUMNS, ROWS, TILE = 32, 16, 64
EQUATOR = 7
IMPOSTOR = ue.load_class(None, "/Script/Project_AshenCrown.ACMassImpostorComponent")


def options():
    # 레벨 전환과 렌더링이 필요하므로 열린 에디터 세션과 NullRHI 실행 차단
    cmd = ue.SystemLibrary.get_command_line().lower()
    if ("-run=pythonscript" not in cmd or "-allowcommandletrendering" not in cmd
            or "-nullrhi" in cmd or not IMPOSTOR):
        raise RuntimeError("에디터 빌드 후 -run=pythonscript -AllowCommandletRendering 으로 실행하세요.")
    parser = argparse.ArgumentParser()
    parser.add_argument("--config", default="/Game/Developers/dnj45/Mass/Config/DA_Mass_Cube")
    parser.add_argument("--name", default="Cube")
    parser.add_argument("--cutover", type=float, default=2.08)
    parser.add_argument("--folder", default=FOLDER)
    parser.add_argument("--clone", action="store_true", help="원본을 유지하고 새 설정에만 임포스터 연결")
    args = bake.options(parser)
    if args.job:
        args.clone = True
    if args.reuse and not args.clone:
        raise ValueError("정적 임포스터 캐시 사용에는 원본을 보존하는 --clone 옵션이 필요합니다.")
    if not 2 <= args.cutover < 3:
        raise ValueError("영문으로 시작하는 에셋 이름과 2 이상 3 미만의 LOD 경계가 필요합니다.")
    return args


def log(message):
    ue.log("AC_IMP " + str(message))


def props(obj, **values):
    for key, value in values.items():
        obj.set_editor_property(key, value)
    return obj


def finish_compilation():
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    ue.SystemLibrary.execute_console_command(world, "Editor.AsyncAssetCompilationFinishAll")


def source(config, name, clone=False):
    asset = ue.load_asset(config)
    if not asset:
        raise ValueError(f"Mass 설정을 찾을 수 없습니다. {config}")
    traits = asset.get_editor_property("config").get_editor_property("traits")
    visuals = [t for t in traits if isinstance(t, ue.MassMovableVisualizationTrait)]
    if len(visuals) != 1:
        raise ValueError("설정 자체에 MassMovableVisualizationTrait이 하나 있어야 합니다.")
    if any(isinstance(t, ue.ACMassAnimationTrait) for t in traits):
        raise ValueError("애니메이션 설정은 정적 베이크 대신 애니메이션 모드를 사용하세요.")
    visual = visuals[0]
    desc = visual.get_editor_property("static_mesh_instance_desc")
    meshes = desc.get_editor_property("meshes")
    # 사용자가 구성한 다중 메시를 보호하기 위해 AC 임포스터가 있는 두 번째 항목만 재생성 허용
    rebuild = len(meshes) == 2 and meshes[1].get_editor_property("ism_component_class") == IMPOSTOR
    if len(meshes) != 1 and not rebuild:
        raise ValueError("단일 메시 또는 기존 AC 임포스터 구성만 지원합니다.")
    near = meshes[0].copy()
    if not near.get_editor_property("mesh") or near.get_editor_property("min_lod_significance") != 0:
        raise ValueError("유효한 원본 메시와 0에서 시작하는 LOD 범위가 필요합니다.")
    if not rebuild and near.get_editor_property("max_lod_significance") < 3:
        raise ValueError("기존에 별도 LOD 범위가 지정된 설정입니다.")
    # 복제 모드는 공통 캐시에서 입력과 결과를 대조한 후 기존 파일 보호
    if clone:
        return asset, visual, desc, near
    # 원본 갱신 모드는 출력 이름이 같은 다른 설정의 에셋 보호를 위해 소유자 태그 확인
    paths = (f"M_MassImp_{name}", f"T_MassImp_{name}_ColorMask", f"T_MassImp_{name}_Normals")
    for package in paths:
        path = f"{FOLDER}/{package}"
        if ASSETS.does_asset_exist(path):
            owner = ASSETS.get_metadata_tag(ue.load_asset(path), OWNER_TAG)
            if owner != asset.get_path_name():
                raise ValueError(f"다른 에셋과 이름이 겹칩니다. --name 값을 바꾸세요. {path}")
    return asset, visual, desc, near


def capture(near, diameter):
    # 런타임 캡처 없이 재사용할 수 있도록 단독 명령릿의 빈 레벨에서만 촬영
    level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    if not level.load_level("/Engine/Maps/Entry"):
        raise RuntimeError("캡처용 레벨을 불러오지 못했습니다.")
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    finish_compilation()
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    mesh = near.get_editor_property("mesh")
    target = RENDER.create_render_target2d(world, TILE, TILE, ue.TextureRenderTargetFormat.RTF_RGBA16F)
    obj = actors.spawn_actor_from_class(ue.StaticMeshActor, ue.Vector(), transient=True)
    eye = actors.spawn_actor_from_class(ue.SceneCapture2D, ue.Vector(), transient=True)
    try:
        component = obj.static_mesh_component
        component.set_mobility(ue.ComponentMobility.MOVABLE)
        component.set_static_mesh(mesh)
        for slot, mat in enumerate(near.get_editor_property("material_overrides")):
            if mat:
                component.set_material(slot, mat)
        camera = props(eye.capture_component2d,
                       capture_every_frame=False, capture_on_movement=False,
                       projection_type=ue.CameraProjectionMode.ORTHOGRAPHIC,
                       ortho_width=diameter, texture_target=target,
                       primitive_render_mode=ue.SceneCapturePrimitiveRenderMode.PRM_USE_SHOW_ONLY_LIST)
        camera.show_only_actor_components(obj)

        def read(channel):
            camera.set_editor_property("capture_source", channel)
            camera.capture_scene()
            return RENDER.read_render_target_raw(world, target, False)

        width, height = TILE * COLUMNS, TILE * ROWS
        # 윤곽의 법선이 배경과 섞일 때 왜곡을 줄이기 위해 투명 영역을 중립값으로 초기화
        color = bytearray(width * height * 4)
        normal = bytearray((128, 128, 128, 255)) * (width * height)
        center = mesh.get_bounds().origin
        distance = 2.0 * diameter
        if not 0 < distance < 40000:
            raise ValueError("메시 크기가 캡처 범위를 벗어납니다.")

        def byte(v):
            return max(0, min(255, round(255.0 * v)))

        for y in range(ROWS):
            # 재생 재질과 같은 각도 규칙으로 수평 방향과 양쪽 극점을 모두 캡처
            pitch = 90.0 * (y - EQUATOR) / (EQUATOR if y < EQUATOR else ROWS - 1 - EQUATOR)
            for x in range(COLUMNS):
                yaw = x * 360.0 / COLUMNS
                rot = ue.Rotator(pitch=-pitch, yaw=yaw + 180.0, roll=0.0)
                eye.set_actor_location_and_rotation(center - rot.get_forward_vector() * distance, rot, False, True)
                depth = read(ue.SceneCaptureSource.SCS_SCENE_DEPTH)
                base = read(ue.SceneCaptureSource.SCS_BASE_COLOR)
                normals = read(ue.SceneCaptureSource.SCS_NORMAL)
                covered = 0
                for j, pixel in enumerate(depth):
                    if not 0.0 < pixel.r < distance + diameter:
                        continue
                    i = 4 * ((TILE*y + j//TILE) * width + TILE*x + j%TILE)
                    c, n = base[j], normals[j]
                    color[i:i+4] = bytes((byte(c.b), byte(c.g), byte(c.r), 255))
                    normal[i:i+4] = bytes((byte(.5+.5*n.b), byte(.5+.5*n.g), byte(.5+.5*n.r), 255))
                    covered += 1
                if not covered or covered == TILE * TILE:
                    raise RuntimeError(f"잘못된 캡처 ({x},{y}) {covered} pixels")
            bake.status(f"시점 촬영 {y+1}/{ROWS} · 마지막 타일 {covered}픽셀", .1 + .7 * (y+1)/ROWS)
        return color, normal
    finally:
        eye.capture_component2d.set_editor_property("texture_target", None)
        actors.destroy_actor(eye)
        actors.destroy_actor(obj)
        RENDER.release_render_target2d(target)


def texture(data, prefix, suffix):
    # 에디터 재임포트용 TGA는 Saved에 보관하고 런타임에는 변환된 텍스처만 사용
    name = f"T_MassImp_{prefix}_{suffix}"
    path = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "MassImpostors" / FOLDER[6:]
    path.mkdir(parents=True, exist_ok=True)
    file = path / (name + ".tga")
    header = struct.pack("<BBB5xHHHHBB", 0, 0, 2, 0, 0, COLUMNS*TILE, ROWS*TILE, 32, 0x28)
    file.write_bytes(header + data)
    task = props(ue.AssetImportTask(), automated=True, save=False, replace_existing=True,
                 filename=str(file), destination_path=FOLDER, destination_name=name,
                 factory=ue.TextureFactory())
    TOOLS.import_asset_tasks([task])
    tex, = task.get_objects()
    props(tex, srgb=False, compression_settings=ue.TextureCompressionSettings.TC_BC7,
          mip_gen_settings=ue.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE,
          virtual_texture_streaming=False)
    finish_compilation()
    if (tex.blueprint_get_size_x(), tex.blueprint_get_size_y()) != (COLUMNS * TILE, ROWS * TILE):
        raise RuntimeError(f"텍스처 해상도 오류 {tex.get_path_name()}")
    return tex

# 정점에서 계산한 시점 방향을 평면 위치와 아틀라스 UV에 공통 적용
# 카메라가 바로 위나 아래에 있을 때에도 촬영 당시의 기준축 유지
BILLBOARD = """
float d = max(length(EyeOS), 1e-5);
float3 v = EyeOS / d;
float azimuth = dot(v.xy,v.xy) < 1e-8 ? 0.0 : atan2(v.y,v.x);
float latitude = asin(clamp(v.z,-1.0,1.0)) * (2.0 / 3.14159265);
float x = floor(frac(azimuth * (0.5 / 3.14159265)) * COLS + 0.5);
float y = floor(MID + latitude * (latitude < 0 ? MID : ROWS-1-MID) + 0.5);
float2 cell = float2(x >= COLS ? 0.0 : x, clamp(y,0.0,ROWS-1.0));

float yaw = cell.x * (6.28318531 / COLS);
float pitch = (cell.y-MID) * (1.57079633 / (cell.y < MID ? MID : ROWS-1-MID));
float sy, cy, sp, cp;
sincos(yaw,sy,cy);
sincos(pitch,sp,cp);
float3 right = float3(sy,-cy,0);
float3 up = float3(-cy*sp,-sy*sp,cp);

// 투영한 경계 상자에 맞춰 평면을 줄이고 필터링에 필요한 여백만 확보
float3 box = BOX_SIZE;
float2 span = saturate(float2(dot(abs(right),box), dot(abs(up),box)) + PADDING);
float2 local = (UV - 0.5) * span;
AtlasUV = (cell + 0.5 + local) / float2(COLS,ROWS);
float3 corner = 100.0 * (local.x*right - local.y*up);

// 화면상의 크기를 유지하면서 평면을 카메라 쪽으로 당겨 바닥과의 교차 완화
return lerp(corner, EyeOS, min(0.25, 42.0/d)) - VertexOS;
"""


def material(prefix, albedo, normals, world_diameter, extent):
    name = f"M_MassImp_{prefix}"
    path = f"{FOLDER}/{name}"
    if ASSETS.does_asset_exist(path):
        mat = ue.load_asset(path)
        GRAPH.delete_all_material_expressions(mat)
    else:
        mat = TOOLS.create_asset(name, FOLDER, ue.Material, ue.MaterialFactoryNew())
    props(mat, blend_mode=ue.BlendMode.BLEND_MASKED, two_sided=False,
          opacity_mask_clip_value=0.5, tangent_space_normal=False,
          max_world_position_offset_displacement=world_diameter * 1.8)
    GRAPH.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)

    def node(kind, x, y, **kwargs):
        cls = getattr(ue, "MaterialExpression" + kind)
        return props(GRAPH.create_material_expression(mat, cls, x, y), **kwargs)

    def link(src, dst, pin="", output=""):
        if not GRAPH.connect_material_expressions(src, output, dst, pin):
            raise RuntimeError(f"{src.get_name()}.{output} -> {dst.get_name()}.{pin} 연결 실패")
        return dst

    def output(src, prop, pin=""):
        if not GRAPH.connect_material_property(src, pin, getattr(ue.MaterialProperty, "MP_" + prop)):
            raise RuntimeError(f"{prop} 연결 실패")

    def custom(title, x, y, size, code, **inputs):
        value = (code.replace("COLS", f"{COLUMNS}.0").replace("ROWS", f"{ROWS}.0")
                 .replace("MID", f"{EQUATOR}.0"))
        obj = node("Custom", x, y, description=title, code=value,
                   output_type=getattr(ue.CustomMaterialOutputType, f"CMOT_FLOAT{size}"),
                   inputs=[props(ue.CustomInput(), input_name=k) for k in inputs])
        for key, expr in inputs.items():
            if isinstance(expr, tuple):
                link(expr[0], obj, key, expr[1])
            else:
                link(expr, obj, key)
        return obj

    def to_world(source, y, pin=""):
        return link(source, node("Transform", -400, y,
                    transform_source_type=ue.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_INSTANCE,
                    transform_type=ue.MaterialVectorCoordTransform.TRANSFORM_WORLD), output=pin)

    # 엔티티별 회전을 반영하기 위해 각 인스턴스의 로컬 좌표계로 카메라 위치 변환
    space = ue.MaterialPositionTransformSource
    eye = link(node("CameraPositionWS", -2500, -245),
               node("TransformPosition", -2200, -240,
                    transform_source_type=space.TRANSFORMPOSSOURCE_WORLD,
                    transform_type=space.TRANSFORMPOSSOURCE_INSTANCE))
    position = node("LocalPosition", -2150, 215, local_origin=ue.LocalPositionOrigin.INSTANCE,
                    included_offsets=ue.PositionIncludedOffsets.EXCLUDE_OFFSETS)
    uv = node("TextureCoordinate", -2150, 0)
    size = f"float3({extent.x:.8f}, {extent.y:.8f}, {extent.z:.8f})"
    code = BILLBOARD.replace("BOX_SIZE", size).replace("PADDING", str(4.0 / TILE))
    offset = custom("Mass Impostor", -1800, 0, 3, code, EyeOS=eye, UV=uv, VertexOS=position)
    atlas = props(ue.CustomOutput(), output_name="AtlasUV", output_type=ue.CustomMaterialOutputType.CMOT_FLOAT2)
    props(offset, additional_outputs=[atlas])
    output(to_world(offset, 580, "return"), "WORLD_POSITION_OFFSET")
    coords = link(offset, node("VertexInterpolator", -1400, -225), output="AtlasUV")

    def sample(tex, y):
        return link(coords, node("TextureSample", -1080, y, texture=tex,
                                  sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR), "UVs")

    rgba = sample(albedo, -470)
    output(rgba, "OPACITY_MASK", "A")
    # 투명한 배경과 섞인 윤곽이 어둡게 번지지 않도록 알파값으로 색상 보정
    rgb = custom("Unpremultiply", -650, -475, 3, "return RGB / max(Alpha, 0.5);",
                 RGB=(rgba, "RGB"), Alpha=(rgba, "A"))
    output(rgb, "BASE_COLOR")
    n = custom("Object normal", -665, 95, 3, "return Encoded * 2.0 - 1.0;", Encoded=(sample(normals, 40), "RGB"))
    output(link(to_world(n, 75), node("Normalize", -160, 75)), "NORMAL")
    errors = GRAPH.recompile_material(mat)
    finish_compilation()
    if errors or GRAPH.get_material_error_expressions(mat):
        raise RuntimeError(f"머티리얼 컴파일 실패 {errors}")
    return mat


def attach(asset, visual, desc, near, mat, diameter, cutover):
    # 원본 메시의 로컬 변환과 경계 중심을 반영해 LOD 전환 시 위치 차이 최소화
    plane = ue.load_asset("/Engine/BasicShapes/Plane")
    extent = near.get_editor_property("mesh").get_bounds()
    scale = diameter / 100.0
    basis = near.get_editor_property("local_transform")
    card = ue.Transform(location=extent.origin, scale=ue.Vector(scale, scale, scale)) * basis
    props(near, max_lod_significance=cutover)
    far = props(ue.MassStaticMeshInstanceVisualizationMeshDesc(), mesh=plane,
                material_overrides=[mat], cast_shadows=False, local_transform=card,
                ism_component_class=IMPOSTOR,
                min_lod_significance=cutover, max_lod_significance=4.0)
    props(desc, meshes=[near, far])
    props(visual, static_mesh_instance_desc=desc)
    if not ASSETS.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError("Mass 설정 저장 실패")
    log(f"{asset.get_path_name()} 전환 기준 {cutover:g}")


def build():
    global FOLDER
    args = options()
    FOLDER = args.folder
    asset, visual, desc, near = source(args.config, args.name, args.clone)
    if args.clone:
        dest = FOLDER + f"/DA_Mass_{args.name}_Static"
        paths = [dest, FOLDER + f"/M_MassImp_{args.name}",
                 FOLDER + f"/T_MassImp_{args.name}_ColorMask", FOLDER + f"/T_MassImp_{args.name}_Normals"]
        if not bake.begin(args, [args.config], paths, "정적 임포스터 · 32×16 시점", __file__):
            return
    elif args.check:
        bake.status("정적 임포스터 검사 완료", 1., "Checked")
        return
    # 촬영 방향에 관계없이 원본이 타일을 넘지 않도록 경계구 양쪽에 여백 확보
    finish_compilation()
    diameter = near.get_editor_property("mesh").get_bounds().sphere_radius * 2.15
    albedo, normals = capture(near, diameter)
    if args.clone:
        if not ASSETS.duplicate_asset(args.config, dest):
            raise RuntimeError(f"새 Mass 설정 복제 실패 {dest}")
        asset, visual, desc, near = source(dest, args.name)
    color = texture(albedo, args.name, "ColorMask")
    normal = texture(normals, args.name, "Normals")
    scale = near.get_editor_property("local_transform").get_editor_property("scale3d")
    bound = diameter * max(abs(scale.x), abs(scale.y), abs(scale.z))
    box_size = near.get_editor_property("mesh").get_bounds().box_extent * (2.0 / diameter)
    mat = material(args.name, color, normal, bound, box_size)

    # 컴파일 오류로 기존 LOD 구성이 손상되지 않도록 생성 에셋 검증 후 설정을 마지막에 저장
    for generated in (color, normal, mat):
        ASSETS.set_metadata_tag(generated, OWNER_TAG, asset.get_path_name())
        if not ASSETS.save_loaded_asset(generated, only_if_is_dirty=False):
            raise RuntimeError(f"저장 실패 {generated.get_path_name()}")
        log(generated.get_path_name())
    attach(asset, visual, desc, near, mat, diameter, args.cutover)
    bake.complete(asset.get_path_name().split(".")[0])


if __name__ == "__main__":
    bake.run(build)
