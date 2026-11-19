"""Explicit TEST fixtures only. Run through Unreal's PythonScriptPlugin commandlet.
Creates three floor assets, a route and a separate playable map; never edits source assets.
"""
import unreal as u

ROOT = '/Game/Tests/ExpeditionRoute'
tools = u.AssetToolsHelpers.get_asset_tools()


def copy(source, name):
    path = ROOT + '/' + name
    if u.EditorAssetLibrary.does_asset_exist(path):
        return u.load_asset(path)
    result = tools.duplicate_asset(name, ROOT, source)
    if not result:
        raise RuntimeError('Cannot create ' + path)
    return result


source = u.load_asset('/Game/Data/Scenarios/DA_Floor_Passage')
if not source:
    raise RuntimeError('Create the existing scenario presentation fixtures first.')
floors = []
for depth in range(1, 4):
    floor = copy(source, 'DA_TEST_Floor_%d' % depth)
    field = copy(source.get_editor_property('battlefield'), 'DA_TEST_Field_%d' % depth)
    scenario = copy(source.get_editor_property('scenario'), 'DA_TEST_Scenario_%d' % depth)
    scenario.set_editor_property('main_objective',
        '[ТЕСТ %d/3] Активировать две печати и дождаться открытия выхода' % depth)
    floor.set_editor_property('battlefield', field)
    floor.set_editor_property('scenario', scenario)
    floor.set_editor_property('require_preparation_confirmation', True)
    floor.set_editor_property('main_reward_gold', 60 if depth == 2 else 0)
    # One existing S2 monster: enough to exercise XP and wounds, without inventing balance.
    waves = source.get_editor_property('waves')
    if waves:
        wave = waves[0]
        wave.set_editor_property('monsters', wave.get_editor_property('monsters')[:1])
        wave.set_editor_property('spawn_round', 0)
        floor.set_editor_property('waves', [wave])
    cache = floor.get_editor_property('cache_config')
    cache.set_editor_property('chance', 1.0 if depth == 2 else 0.0)
    cache.set_editor_property('force_placement', depth == 2)
    cache.set_editor_property('forced_position', u.IntPoint(6, 2))
    floor.set_editor_property('cache_config', cache)
    for obj in (field, scenario, floor):
        u.EditorAssetLibrary.save_loaded_asset(obj)
    floors.append(floor)

factory = u.DataAssetFactory()
factory.set_editor_property('data_asset_class', u.ExpeditionDefinition)
route = u.load_asset(ROOT + '/DA_TEST_Route') if u.EditorAssetLibrary.does_asset_exist(ROOT + '/DA_TEST_Route') else tools.create_asset('DA_TEST_Route', ROOT, u.ExpeditionDefinition, factory)
route.set_editor_property('goal', '[ТЕСТ МАРШРУТА] Пройти 3 проверочных этажа и доставить тестовую реликвию')
route.set_editor_property('floors', floors)
route.set_editor_property('target_depth', 3)
route.set_editor_property('delivery_reward_gold', 100)
route.set_editor_property('relic_id', 'TEST_Relic')
route.set_editor_property('unlock_milestone_id', 'TEST_RouteComplete')
u.EditorAssetLibrary.save_loaded_asset(route)

base_gm = u.load_asset('/Game/Core/BP_DungeonBattleGameMode')
if not base_gm:
    raise RuntimeError('Scenario presentation GameMode is missing.')
gm = copy(base_gm, 'BP_TEST_ExpeditionGameMode')
defaults = u.get_default_object(gm.generated_class())
defaults.set_editor_property('floor_definition', floors[0])
defaults.set_editor_property('expedition_definition', route)
defaults.set_editor_property('save_slot_name', 'Dungeon_TEST_Route')
u.EditorAssetLibrary.save_loaded_asset(gm)
map_path = ROOT + '/L_TEST_ExpeditionRoute'
if not u.EditorAssetLibrary.does_asset_exist(map_path):
    copy(u.load_asset('/Game/Maps/L_Battle'), 'L_TEST_ExpeditionRoute')
world = u.EditorLoadingAndSavingUtils.load_map(map_path)
world.get_world_settings().set_editor_property('default_game_mode', gm.generated_class())
u.EditorLoadingAndSavingUtils.save_map(world, map_path)
u.log('TEST route created: ' + map_path)
