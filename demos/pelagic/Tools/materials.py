"""Builds every material in Pelagic, in the headless editor, through the MCP's Python tool or -run=pythonscript.
MIT Licensed - rarecube
The shading itself is in Shaders/Pelagic.ush. A material here is a few wires and one line that calls it."""
import unreal as ue

ROOT = '/Game/Pelagic'
VECTORS = 20
edit, tools, assets = ue.MaterialEditingLibrary, ue.AssetToolsHelpers.get_asset_tools(), ue.EditorAssetLibrary
P = ue.MaterialProperty
F1, F2, F3, F4 = [getattr(ue.CustomMaterialOutputType, 'CMOT_FLOAT%d' % n) for n in (1, 2, 3, 4)]


def fresh(name, kind, factory):
    path = ROOT + '/' + name
    if assets.does_asset_exist(path):
        assets.delete_asset(path)
    return tools.create_asset(name, ROOT, kind, factory)


def collection():
    path = ROOT + '/PC_Pelagic'
    pc = assets.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset('PC_Pelagic', ROOT, ue.MaterialParameterCollection, ue.MaterialParameterCollectionFactoryNew())
    if len(pc.get_editor_property('vector_parameters')) != VECTORS:
        rows = []
        for i in range(VECTORS):
            row = ue.CollectionVectorParameter()
            row.set_editor_property('parameter_name', 'P%d' % i)
            row.set_editor_property('default_value', ue.LinearColor(0, 0, 0, 0))
            rows.append(row)
        pc.set_editor_property('vector_parameters', rows)
    return pc


class Sheet:
    """One material: named inputs, and lines of HLSL that use them"""

    def __init__(self, name, **settings):
        self.m = fresh(name, ue.Material, ue.MaterialFactoryNew())
        for key, value in settings.items():
            self.m.set_editor_property(key, value)
        self.wires, self.row = {}, 0

    def node(self, kind, **settings):
        n = edit.create_material_expression(self.m, kind, -900, self.row * 160)
        self.row += 1
        for key, value in settings.items():
            n.set_editor_property(key, value)
        return n

    def feed(self, name, node, out=''):
        self.wires[name] = (node, out)

    def basics(self, instance=0):
        # The collection has to be wired in for the shader to see it
        self.feed('Pc', self.node(ue.MaterialExpressionCollectionParameter, collection=PC, parameter_name='P0'))
        self.feed('Rel', self.node(ue.MaterialExpressionWorldPosition, world_position_shader_offset=ue.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE))
        for i in range(4):
            self.feed('Uv%d' % i, self.node(ue.MaterialExpressionTextureCoordinate, coordinate_index=i))
        self.feed('N', self.node(ue.MaterialExpressionVertexNormalWS))
        self.feed('Tex', self.node(ue.MaterialExpressionTextureObjectParameter, parameter_name='Ripples', sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, texture=ue.load_asset('/Engine/EngineMaterials/DefaultDiffuse')))
        self.feed('Land', self.node(ue.MaterialExpressionTextureObjectParameter, parameter_name='Land', sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR, texture=ue.load_asset('/Engine/EngineMaterials/DefaultDiffuse')))
        for i in range(instance):
            self.feed('I%d' % i, self.node(ue.MaterialExpressionPerInstanceCustomData, data_index=i))
        return self

    def code(self, lines, kind, uses):
        names = ['Pc'] + uses
        n = self.node(ue.MaterialExpressionCustom, code=lines, output_type=kind, include_file_paths=['/Project/Pelagic.ush'])
        pins = []
        for name in names:
            pin = ue.CustomInput()
            pin.set_editor_property('input_name', name)
            pins.append(pin)
        n.set_editor_property('inputs', pins)
        for name in names:
            node, out = self.wires[name]
            if not edit.connect_material_expressions(node, out, n, name):
                raise RuntimeError('%s: no pin %s' % (self.m.get_name(), name))
        return n

    def out(self, prop, lines, kind, uses):
        if not edit.connect_material_property(self.code(lines, kind, uses), '', prop):
            raise RuntimeError('%s: cannot connect %s' % (self.m.get_name(), prop))

    def pack(self, vertex, uses, *values):
        """vertex: HLSL that runs once a vertex. Each of values is a float2 it hands on: the pixels find them as Uv0, Uv1..."""
        made = []
        for value in values:
            across = self.node(ue.MaterialExpressionVertexInterpolator)
            if not edit.connect_material_expressions(self.code(vertex + 'return ' + value + ';', F2, uses), '', across, ''):
                raise RuntimeError('%s: cannot hand on %s' % (self.m.get_name(), value))
            made.append(across)
        for i, across in enumerate(made):
            self.feed('Uv%d' % i, across)

    def done(self):
        edit.layout_material_expressions(self.m)
        try:
            errors = edit.recompile_material(self.m)
        except RuntimeError as why:
            # A light editor (-nullrhi) can't try the shaders out. The cook will, and says so if one is wrong.
            errors = [] if 'no renderer' in str(why) else [why]
        assets.save_loaded_asset(self.m, False)
        return [self.m.get_name()] + [str(e)[:600] for e in (errors or [])]


PC = collection()
UNLIT = dict(shading_model=ue.MaterialShadingModel.MSM_UNLIT)
CARDS = dict(UNLIT, blend_mode=ue.BlendMode.BLEND_ALPHA_COMPOSITE, two_sided=True, used_with_instanced_static_meshes=True, disable_depth_test=False)
EYE = 'const float3 P = Rel * 0.01 + PlEye; '
report = []

# ---------------------------------------------------------------- the sea, from above: Unreal's Single Layer Water
SWELL = EYE + 'const FPlSurface S = PlSurface(P.xy, length(Rel.xy) * 0.01); '
s = Sheet('M_Sea', shading_model=ue.MaterialShadingModel.MSM_SINGLE_LAYER_WATER, two_sided=False).basics()
s.out(P.MP_WORLD_POSITION_OFFSET, SWELL + 'return S.Offset * 100.0;', F3, ['Rel'])
s.pack(SWELL, ['Rel'], 'S.Normal.xy', 'P.xy', 'float2(S.Crest, 0)')
s.out(P.MP_EMISSIVE_COLOR, 'return PlSeaTop(Rel, Uv0, Uv1, Uv2.x, Tex, TexSampler);', F3, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Tex'])
for prop, value in ((P.MP_ROUGHNESS, 0.12), (P.MP_SPECULAR, 0.25), (P.MP_METALLIC, 0.0), (P.MP_OPACITY, 0.0)):
    edit.connect_material_property(s.node(ue.MaterialExpressionConstant, r=value), '', prop)
water = s.node(ue.MaterialExpressionSingleLayerWaterMaterialOutput)
for pin, lines in (('ScatteringCoefficients', 'return PlScatter() * 0.01;'), ('AbsorptionCoefficients', 'return PlAbsorb * 0.01;')):
    edit.connect_material_expressions(s.code(lines, F3, []), '', water, pin)
report.append(s.done())

# ---------------------------------------------------------------- the sea, from below: a window of sky in a mirror
s = Sheet('M_SeaUnder', **UNLIT).basics()
s.out(P.MP_WORLD_POSITION_OFFSET, SWELL + 'return S.Offset * 100.0;', F3, ['Rel'])
s.pack(SWELL, ['Rel'], 'S.Normal.xy', 'P.xy', 'float2(S.Crest, 0)')
s.out(P.MP_EMISSIVE_COLOR, 'return PlSeaBelow(Rel, Uv0, Uv1, Uv2.x, Tex, TexSampler);', F3, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Tex'])
report.append(s.done())

# ---------------------------------------------------------------- everything past the last thing you can see
s = Sheet('M_Sky', **UNLIT).basics()
s.out(P.MP_EMISSIVE_COLOR, 'return PlDome(normalize(Rel), Tex, TexSampler);', F3, ['Rel', 'Tex'])
report.append(s.done())

# ---------------------------------------------------------------- dolphins. Instance: phase, beat, turn, dive, hide + seed, turn as a quaternion
s = Sheet('M_Dolphin', used_with_instanced_static_meshes=True, **UNLIT).basics(9)
BODY = 'const float4 Q = float4(I5, I6, I7, I8); const float3 L = float3(Uv1, Uv2.x); const FPlBody B = PlBend(L, PlTurn(float4(-Q.xyz, Q.w), N), float4(I0, I1, I2, I3)); const float Big = PlScale(floor(I4)); '
USES = ['Uv1', 'Uv2', 'N'] + ['I%d' % i for i in range(9)]
s.out(P.MP_WORLD_POSITION_OFFSET, BODY + 'return PlTurn(Q, B.Position * Big - L) * 100.0;', F3, USES)
s.pack(BODY + 'const float3 W = PlTurn(Q, B.Normal); ', ['Uv0'] + USES, 'Uv0', 'Uv1', 'float2(Uv2.x, I4)', 'W.xy', 'float2(W.z, 0)')
s.out(P.MP_EMISSIVE_COLOR, EYE + 'return PlSkin(floor(Uv2.y), Uv0, float3(Uv1, Uv2.x), float3(Uv3, Uv4.x), P, PlEye, frac(Uv2.y), 1, Tex, TexSampler);', F3, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Uv3', 'Uv4', 'Tex'])
report.append(s.done())

# ---------------------------------------------------------------- rings. Instance: hue, state (0 next, 1 waiting, 2 taken), when
s = Sheet('M_Ring', used_with_instanced_static_meshes=True, **UNLIT).basics(3)
s.pack('', ['Uv0', 'N', 'I0', 'I1', 'I2'], 'Uv0', 'float2(I0, I1)', 'float2(I2, N.x)', 'N.yz')
s.out(P.MP_EMISSIVE_COLOR, EYE + 'return PlRingLight(Uv0, Uv1.x, Uv1.y, Uv2.x, P, float3(Uv2.y, Uv3));', F3, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Uv3'])
report.append(s.done())

# ---------------------------------------------------------------- spray, bubbles and sparks. Instance: from, when, speed, size, kind
s = Sheet('M_Drops', **CARDS).basics(9)
USES = ['Rel', 'Uv0'] + ['I%d' % i for i in range(9)]
DROP = 'const FPlDrop D = PlDrop(Uv0, float3(I0, I1, I2), I3, float3(I4, I5, I6), I7, I8, PlEye); '
s.out(P.MP_WORLD_POSITION_OFFSET, DROP + 'return (D.Position - PlEye) * 100.0 - Rel;', F3, USES)
s.pack(DROP, USES, 'Uv0', 'float2(D.Life, I8)', 'float2(frac(I3 * 7.31 + I7 * 91.7), I7)')
s.out(P.MP_EMISSIVE_COLOR, EYE + 'return PlDropColor(Uv0, Uv1.x, Uv1.y, Uv2.x, Uv2.y, P, Tex, TexSampler).rgb;', F3, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Tex'])
s.out(P.MP_OPACITY, EYE + 'return PlDropColor(Uv0, Uv1.x, Uv1.y, Uv2.x, Uv2.y, P, Tex, TexSampler).a;', F1, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Tex'])
report.append(s.done())

# ---------------------------------------------------------------- drifting specks. Instance: where in the box, size
s = Sheet('M_Snow', **CARDS).basics(4)
USES = ['Rel', 'Uv0', 'I0', 'I1', 'I2', 'I3']
SNOW = 'const float4 D = PlSnow(Uv0, float3(I0, I1, I2), I3); '
s.out(P.MP_WORLD_POSITION_OFFSET, SNOW + 'return (D.xyz - PlEye) * 100.0 - Rel;', F3, USES)
s.pack(SNOW, USES, 'Uv0', 'float2(D.w, I3)')
s.out(P.MP_EMISSIVE_COLOR, 'return PlSnowColor(Uv0, Uv1.x, Uv1.y).rgb;', F3, ['Uv0', 'Uv1'])
s.out(P.MP_OPACITY, 'return PlSnowColor(Uv0, Uv1.x, Uv1.y).a;', F1, ['Uv0', 'Uv1'])
report.append(s.done())

# ---------------------------------------------------------------- the sea bed
s = Sheet('M_Floor', **UNLIT).basics()
s.out(P.MP_WORLD_POSITION_OFFSET, EYE + 'return float3(0, 0, PlLand(P.xy, Land, LandSampler).z * 100.0 - (Rel.z + PlEye.z * 100.0));', F3, ['Rel', 'Land'])
s.out(P.MP_EMISSIVE_COLOR, EYE + 'return PlSand(P, Tex, TexSampler, Land, LandSampler);', F3, ['Rel', 'Tex', 'Land'])
report.append(s.done())

# ---------------------------------------------------------------- what stands on it. Instance: kind, tint
s = Sheet('M_Reef', used_with_instanced_static_meshes=True, two_sided=True, **UNLIT).basics(2)
s.pack('', ['Uv0', 'N', 'I0', 'I1'], 'Uv0', 'N.xy', 'float2(N.z, I0)', 'float2(I1, 0)')
s.out(P.MP_EMISSIVE_COLOR, EYE + 'return PlReef(Uv0, float3(Uv1, Uv2.x), Uv2.y, Uv3.x, P, Tex, TexSampler);', F3, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Uv3', 'Tex'])
report.append(s.done())

# ---------------------------------------------------------------- weed. Instance: where in the box, height, seed
s = Sheet('M_Kelp', used_with_instanced_static_meshes=True, two_sided=True, **UNLIT).basics(4)
USES = ['Rel', 'Uv0', 'I0', 'I1', 'I2', 'I3', 'Tex', 'Land']
KELP = 'const float4 D = PlKelp(Uv0, float2(I0, I1), I2, I3, Tex, TexSampler, Land, LandSampler); '
s.out(P.MP_WORLD_POSITION_OFFSET, KELP + 'return (D.xyz - PlEye) * 100.0 - Rel;', F3, USES)
s.pack('', ['Uv0', 'I3'], 'Uv0', 'float2(I3, 0)')
s.out(P.MP_EMISSIVE_COLOR, EYE + 'return PlKelpColor(Uv0, Uv1.x, P, Tex, TexSampler);', F3, ['Rel', 'Uv0', 'Uv1', 'Tex'])
report.append(s.done())

# ---------------------------------------------------------------- fish. Instance: turn, tilt, tail, size, kind + seed
s = Sheet('M_Fish', used_with_instanced_static_meshes=True, two_sided=True, **UNLIT).basics(5)
USES = ['Uv1', 'Uv2', 'N', 'I0', 'I1', 'I2', 'I3']
FISH = 'const float3 L = float3(Uv1, Uv2.x); const FPlFish D = PlFish(L, N, float4(I0, I1, I2, I3)); '
s.out(P.MP_WORLD_POSITION_OFFSET, FISH + 'return (D.Position - L) * 100.0;', F3, USES)
s.pack(FISH, ['Uv0', 'I4'] + USES, 'Uv0', 'D.Normal.xy', 'float2(D.Normal.z, I4)')
s.out(P.MP_EMISSIVE_COLOR, EYE + 'return PlFishColor(Uv0, float3(Uv1, Uv2.x), Uv2.y, P, Tex, TexSampler);', F3, ['Rel', 'Uv0', 'Uv1', 'Uv2', 'Tex'])
report.append(s.done())

# ---------------------------------------------------------------- an empty level: the game fills it when it starts
if not assets.does_asset_exist('/Game/Pelagic/Sea'):
    ue.get_editor_subsystem(ue.LevelEditorSubsystem).new_level('/Game/Pelagic/Sea')
    ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level()
assets.save_loaded_asset(PC, False)
print('PELAGIC', report)
report
