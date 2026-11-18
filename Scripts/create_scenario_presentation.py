"""Run with UnrealEditor-Cmd -SCCProvider=None -EnablePlugins=PythonScriptPlugin -run=pythonscript
-script=Scripts/create_scenario_presentation.py. Creates the playable UI control floor.
"""
import unreal as u

assets = u.AssetToolsHelpers.get_asset_tools()


def asset(name, cls, folder, factory):
    path = folder + '/' + name
    return u.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path) else assets.create_asset(name, folder, cls, factory)


def material(name, color, frame=False, opaque=False):
    path = '/Game/Grid/Scenario'
    existing = u.load_asset(path + '/' + name) if u.EditorAssetLibrary.does_asset_exist(path + '/' + name) else None
    if existing:
        return existing
    mat = assets.create_asset(name, path, u.Material, u.MaterialFactoryNew())
    mat.set_editor_property('shading_model', u.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property('two_sided', True)
    mat.set_editor_property('used_with_instanced_static_meshes', True)
    rgb = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionConstant3Vector)
    rgb.set_editor_property('constant', u.LinearColor(*color, 1))
    u.MaterialEditingLibrary.connect_material_property(rgb, '', u.MaterialProperty.MP_EMISSIVE_COLOR)
    if not opaque:
        mat.set_editor_property('blend_mode', u.BlendMode.BLEND_TRANSLUCENT)
        if frame:
            uv = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionTextureCoordinate)
            opacity = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionCustom)
            custom_input = u.CustomInput()
            custom_input.set_editor_property('input_name', 'UV')
            opacity.set_editor_property('inputs', [custom_input])
            opacity.set_editor_property('output_type', u.CustomMaterialOutputType.CMOT_FLOAT1)
            opacity.set_editor_property('code', 'return max(abs(UV.x-0.5),abs(UV.y-0.5)) > 0.43 ? 0.65 : 0.0;')
            u.MaterialEditingLibrary.connect_material_expressions(uv, '', opacity, 'UV')
        else:
            opacity = u.MaterialEditingLibrary.create_material_expression(mat, u.MaterialExpressionConstant)
            opacity.set_editor_property('r', .18)
        u.MaterialEditingLibrary.connect_material_property(opacity, '', u.MaterialProperty.MP_OPACITY)
    u.MaterialEditingLibrary.recompile_material(mat)
    u.EditorAssetLibrary.save_loaded_asset(mat)
    return mat


material('M_Entrance', (.12, .65, 1), frame=True)
material('M_ForwardExit', (.12, .9, .3), frame=True)
material('M_SpawnWarning', (1, .55, .05), frame=True)
for name, color in [('Seal', (.25, .55, .85)), ('Mechanism', (.7, .5, .2)),
                    ('Source', (.3, .85, .65)), ('Cache', (.6, .35, .12))]:
    material('M_Object_' + name, color, opaque=True)

factory = u.DataAssetFactory()
factory.set_editor_property('data_asset_class', u.ScenarioDefinition)
scenario = asset('DA_Scenario_Passage', u.ScenarioDefinition, '/Game/Data/Scenarios', factory)
scenario.set_editor_property('type', u.ScenarioType.OPEN_PASSAGE)
scenario.set_editor_property('main_objective', 'Активировать обе печати и защитить механизм до открытия выхода')
scenario.set_editor_property('seal_ids', [0, 1])
scenario.set_editor_property('protected_object_id', 2)
u.EditorAssetLibrary.save_loaded_asset(scenario)

base = u.load_asset('/Game/Data/DA_Battlefield_Default')
field = u.load_asset('/Game/Data/Scenarios/DA_Battlefield_Passage') if u.EditorAssetLibrary.does_asset_exist('/Game/Data/Scenarios/DA_Battlefield_Passage') else None
if not field:
    field = assets.duplicate_asset('DA_Battlefield_Passage', '/Game/Data/Scenarios', base)
# An open control layout; the legacy battlefield asset is preserved.
field.set_editor_property('tile_overrides', [])
field.set_editor_property('random_seed', 6101)

# Freeze Sprint 2 variants independently of legacy/target progression assets.
def duplicate(name, source):
    path = '/Game/Data/Scenarios/S2/' + name
    return u.load_asset(path) if u.EditorAssetLibrary.does_asset_exist(path) else assets.duplicate_asset(name, '/Game/Data/Scenarios/S2', u.load_asset(source))


abilities = {}
for kind in ['ShieldBash', 'Lunge', 'Fireball']:
    ability = duplicate('DA_Ability_' + kind + '_S2', '/Game/Data/Abilities/DA_Ability_' + kind)
    effects = list(ability.get_editor_property('effects'))
    if kind == 'ShieldBash':
        effects[0].set_editor_property('amount', 2)
        ability.set_editor_property('cooldown', 0)
    else:
        ability.set_editor_property('cooldown', 1)
    if kind == 'Fireball':
        for effect in effects:
            effect.set_editor_property('filter', u.TargetFilter.UNITS_AND_DESTRUCTIBLE_OBJECTS)
    ability.set_editor_property('effects', effects)
    abilities[kind] = ability
    u.EditorAssetLibrary.save_loaded_asset(ability)

placements = list(field.get_editor_property('hero_placements'))
for index, (kind, skill, hp, pos) in enumerate([
    ('Knight', 'ShieldBash', 6, (1, 2)), ('Ranger', 'Lunge', 4, (2, 1)), ('Mage', 'Fireball', 3, (3, 1))]):
    hero = duplicate('DA_Hero_' + kind + '_S2', '/Game/Data/DA_Hero_' + kind)
    entry = u.UnitAbilityEntry()
    entry.set_editor_property('ability', abilities[skill])
    hero.set_editor_property('abilities', [entry])
    hero.set_editor_property('max_health', hp)
    hero.set_editor_property('move_points', 5)
    placements[index].set_editor_property('hero', hero)
    placements[index].set_editor_property('position', u.IntPoint(*pos))
    u.EditorAssetLibrary.save_loaded_asset(hero)
field.set_editor_property('hero_placements', placements)

monsters = {}
for kind, hp, move, damage, minimum, maximum in [
    ('Minion', 1, 3, 1, 1, 1), ('Warrior', 3, 2, 2, 1, 1), ('Mage', 2, 2, 1, 2, 3)]:
    strike = duplicate('DA_Ability_Strike_' + kind + '_S2', '/Game/Data/Abilities/DA_Ability_Strike')
    targeting = strike.get_editor_property('targeting')
    targeting.set_editor_property('min_range', minimum)
    targeting.set_editor_property('max_range', maximum)
    strike.set_editor_property('targeting', targeting)
    effects = list(strike.get_editor_property('effects'))
    effects[0].set_editor_property('amount', damage)
    effects[0].set_editor_property('filter', u.TargetFilter.UNITS_AND_DESTRUCTIBLE_OBJECTS)
    strike.set_editor_property('effects', effects)
    monster = duplicate('DA_Monster_Skeleton' + kind + '_S2', '/Game/Data/DA_Monster_Skeleton' + kind)
    entry = u.UnitAbilityEntry()
    entry.set_editor_property('ability', strike)
    monster.set_editor_property('abilities', [entry])
    monster.set_editor_property('max_health', hp)
    monster.set_editor_property('move_points', move)
    profile = monster.get_editor_property('behavior_profile')
    if kind == 'Mage':
        profile.set_editor_property('damage_weight', 6)
        profile.set_editor_property('kill_weight', 24)
        profile.set_editor_property('object_damage_weight', 12)
        profile.set_editor_property('object_kill_weight', 24)
        profile.set_editor_property('preferred_distance', 3)
        profile.set_editor_property('primary_target', u.AIPrimaryTarget.PROTECTED_OBJECT)
    monster.set_editor_property('behavior_profile', profile)
    monsters[kind] = monster
    u.EditorAssetLibrary.save_loaded_asset(strike)
    u.EditorAssetLibrary.save_loaded_asset(monster)
u.EditorAssetLibrary.save_loaded_asset(field)

factory = u.DataAssetFactory()
factory.set_editor_property('data_asset_class', u.FloorDefinition)
floor = asset('DA_Floor_Passage', u.FloorDefinition, '/Game/Data/Scenarios', factory)
floor.set_editor_property('battlefield', field)
floor.set_editor_property('scenario', scenario)
floor.set_editor_property('profile', u.DungeonDataProfile.SCENARIO_PROTOTYPE)
objects = []
for ident, kind, x, y, hp in [(0, u.ObjectiveObjectType.SEAL, 3, 2, 0),
                              (1, u.ObjectiveObjectType.SEAL, 5, 5, 0),
                              (2, u.ObjectiveObjectType.MECHANISM, 4, 4, 6)]:
    obj = u.ObjectiveObjectDefinition()
    obj.set_editor_property('object_id', ident)
    obj.set_editor_property('type', kind)
    obj.set_editor_property('position', u.IntPoint(x, y))
    obj.set_editor_property('max_health', hp)
    objects.append(obj)
floor.set_editor_property('objects', objects)
cache = floor.get_editor_property('cache_config')
cache.set_editor_property('force_placement', True)
cache.set_editor_property('forced_position', u.IntPoint(6, 2))
floor.set_editor_property('cache_config', cache)
floor.set_editor_property('entrance_tiles', [u.IntPoint(1, 1), u.IntPoint(1, 2)])
floor.set_editor_property('exit_tiles', [u.IntPoint(6, 6), u.IntPoint(6, 7)])
floor.set_editor_property('main_reward_gold', 0)
waves = []
next_id = 0
for wave_id, round_number, types in [(0, 0, ['Minion', 'Warrior', 'Mage']),
                                      (1, 2, ['Minion', 'Mage']), (2, 4, ['Warrior', 'Mage'])]:
    wave = u.WaveDefinition()
    wave.set_editor_property('wave_id', wave_id)
    wave.set_editor_property('spawn_round', round_number)
    entries = []
    for kind in types:
        entry = u.WaveMonsterDefinition()
        entry.set_editor_property('spawn_id', next_id)
        entry.set_editor_property('monster', monsters[kind])
        next_id += 1
        entries.append(entry)
    wave.set_editor_property('monsters', entries)
    waves.append(wave)
floor.set_editor_property('waves', waves)
u.EditorAssetLibrary.save_loaded_asset(floor)

mode_class = u.load_class(None, '/Game/Core/BP_DungeonBattleGameMode.BP_DungeonBattleGameMode_C')
mode = u.get_default_object(mode_class)
mode.set_editor_property('floor_definition', floor)
u.EditorAssetLibrary.save_asset('/Game/Core/BP_DungeonBattleGameMode')
u.log('Scenario presentation assets created.')
