"""Persist the real ScenarioPrototype command journals as a reviewable Russian report."""
from pathlib import Path
import csv
import hashlib
import itertools
import json
import re
import shutil

root = Path(__file__).resolve().parents[1]
source = root / 'Saved/Playtests/ScenarioPrototype'
destination = root / 'Documentation/Playtests/ScenarioPrototype-2026-11-18'
destination.mkdir(parents=True, exist_ok=True)
rows = list(csv.DictReader((source / 'summary.tsv').read_text(encoding='utf-8-sig').splitlines(), delimiter='\t'))
assert len(rows) == 10
heroes_re = re.compile(r'U(\d+) DA_Hero_(\S+)_S2 \((\d+),(\d+)\) HP(\d+)/(\d+) presence=(\d+)')
monsters_re = re.compile(r'U(\d+) DA_Monster_(\S+)_S2 \((\d+),(\d+)\) HP(\d+)/(\d+) presence=(\d+)')
names = {'U3': 'Рц', 'U4': 'Рб', 'U5': 'Мг'}
results = {'Victory': 'Выход вперёд', 'Retreat': 'Отход', 'Defeat': 'Полная гибель', 'None': 'Не завершён'}


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def short_action(action):
    for key, value in names.items():
        action = re.sub(r'\b' + key + r'\b', value, action)
    replacements = {
        'MOVE': 'перемещение', 'CAST DA_Ability_ShieldBash_S2 at': 'щит →',
        'CAST DA_Ability_Lunge_S2 at': 'выпад →', 'CAST DA_Ability_Fireball_S2 at': 'огненный шар →',
        'INTERACT object0 at': 'первая печать', 'INTERACT object1 at': 'вторая печать',
        'INTERACT object3 at': 'тайник', 'EVACUATE': 'эвакуация',
        'predicted-mechanism-loss=': 'предпросмотр урона механизму=',
        'predicted-task-failure=': 'предупреждение о провале=',
        'END TURN (resolve announced intents, progress, scheduled spawns)': 'Завершить ход: намерения → задача → волны',
        'NEXT TURN': 'Начало следующего хода', 'PHASE Preparation': 'Подготовка: первая волна и герои',
        'PHASE WaveSpawn': 'Конец раунда: обработаны сценарий и расписание',
        'PHASE Finished': 'Бой завершён', 'CONFIRM direction=1': 'Подтверждение: вперёд',
        'CONFIRM direction=2': 'Подтверждение: ко входу', 'remaining=': 'останутся=',
        'main-reward-eligible=': 'основная награда доступна=', 'direction=1': '(вперёд)',
        'direction=2': '(ко входу)', 'START': 'Начало управления', 'FINAL': 'Итоговое состояние', ' -> ': ' → ',
    }
    for old, new in replacements.items():
        action = action.replace(old, new)
    return action


metrics = []
for row in rows:
    run = row['run']
    file = source / (run + '.txt')
    lines = file.read_text(encoding='utf-8-sig').splitlines()
    shutil.copy2(file, destination / file.name)
    state_lines = [line for line in lines if re.match(r'^R\d+ \| ', line)]
    final = next(line for line in reversed(state_lines) if ' | FINAL | ' in line)
    heroes = heroes_re.findall(final)
    hp = '/'.join(next(unit[4] for unit in heroes if unit[1] == kind) for kind in ('Knight', 'Ranger', 'Mage'))
    living = sum(int(unit[4]) > 0 for unit in monsters_re.findall(final))
    before_task_end = [line for line in state_lines if re.search(r'task=[01] ', line)]
    diameter = 0
    for line in before_task_end:
        live = [(int(unit[2]), int(unit[3])) for unit in heroes_re.findall(line) if unit[6] == '0']
        diameter = max(diameter, max((abs(a[0]-b[0]) + abs(a[1]-b[1]) for a,b in itertools.combinations(live, 2)), default=0))
    if 'concentrated' in run and run.endswith('-normal'):
        assert diameter <= 3, (run, diameter)
    deferred = len(re.findall(r'SPAWN #[^;]*deferred=1;', final))
    seal_events = [line.split(' | ')[:2] for line in state_lines if 'INTERACT object0 ' in line or 'INTERACT object1 ' in line]
    opened = next((re.match(r'R(\d+)', line).group(1) for line in state_lines if 'exit=1 ' in line), '—')
    failed = next((re.match(r'R(\d+)', line).group(1) for line in state_lines if 'task=3 ' in line), '—')
    reward = next(line for line in lines if line.startswith('REWARD FACTS'))
    actual_cache_interactions = sum('INTERACT object3 ' in line for line in state_lines)
    assert actual_cache_interactions == int(row['cacheOpened'])
    m = dict(row, finalHP=hp, livingMonsters=living, maxDiameterBeforeTaskEnd=diameter,
             deferredAtFinish=deferred, exitOpenedAfterRound=opened, failedDuringRound=failed, rewardFacts=reward,
             seals=seal_events, journalSha256=digest(file))
    metrics.append(m)

    text = [f'# {run}', '', f"Seed: **{row['seed']}**. Итог: **{results[row['result']]}**, раунд **{row['round']}**.",
            f"HP Рыцарь/Разбойник/Маг: **{hp}**; механизм: **{row['mechanismHP']}/6**; тайник открыт: **{'да' if row['cacheOpened']=='1' else 'нет'}**.",
            f"Погибших: {row['fallen']}; живых монстров в конце: {living}; XP в общем пуле: {int(row['XP-sixths'])/6:g}.", '',
            'Рц = Рыцарь U3, Рб = Разбойник U4, Мг = Маг U5. Указаны выбранные клетки способностей; снаряд может быть перехвачен раньше.',
            'Движение — обычная команда с началом и концом пути; выпад может дополнительно смещать героя в рамках способности.', '',
            '| Раунд | Действие / граница фаз | HP механизма | Прогресс |', '| --: | :-- | --: | :-- |']
    for line in state_lines:
        parts = line.split(' | ')
        mech = re.search(r'mech=(\d+)/6', parts[3]).group(1)
        progress = re.search(r'progress=(\d/2)', parts[3]).group(1)
        text.append(f'| {parts[0][1:]} | {short_action(parts[1])} | {mech}/6 | {progress} |')
    text += ['', f'[Полный журнал состояний, намерений, CD и назначенных появлений]({file.name}).', '',
             '```text', reward, '```', '']
    (destination / (run + '.md')).write_text('\n'.join(text), encoding='utf-8')

(destination / 'summary.json').write_text(json.dumps(metrics, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
shutil.copy2(source / 'summary.tsv', destination / 'summary.tsv')

asset_files = sorted((root / 'Content/Data/Scenarios').rglob('*.uasset'))
asset_files += [root / 'Content/Data/DA_BattleRules.uasset', root / 'Scripts/create_scenario_presentation.py',
                root / 'Source/Dungeon/Tests/ScenarioPrototypePlaythroughSpec.cpp']
manifest = {str(path.relative_to(root)).replace('\\', '/'): digest(path) for path in asset_files}
(destination / 'manifest-sha256.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf-8')

test_report = json.loads((root / 'Saved/Automation/ScenarioPrototype-Full/index.json').read_text(encoding='utf-8-sig'))
test_count = len(test_report['tests'])
assert test_report['failed'] == 0

report = [
    '# ScenarioPrototype — контрольные прохождения С2', '', 'Дата: 18 ноября 2026, Europe/Istanbul. Unreal Engine 5.7.4.', '',
    'Выполнены **10 автоматизированных прохождений реального боя**: четыре сочетания тактики и посещения тайника на двух seed, отдельный ранний отход и отдельное разрушение механизма. '
    'Команды проходят через `UBattleSubsystem::TryExecute`; это не ручная игра мышью и не экранные фикстуры результатов. '
    'Использованы изолированные Game-world внутри Unreal Automation. Для синхронного прогона изменена только пауза показа действий монстров: `MonsterActionDelay=0`. '
    'HP, позиции, состав волн, урон, AI, ресурсы и состояние задачи во время игры напрямую не редактировались. Сохранения игрока не записывались.', '',
    '## Проверенная конфигурация', '',
    '| Параметр | Фактически запущено |', '| :-- | :-- |',
    '| Профиль и этаж | `ScenarioPrototype`, `/Game/Data/Scenarios/DA_Floor_Passage` |',
    '| Герои / старт | Рыцарь 6 HP, Разбойник 4 HP, Маг 3 HP; MP=5; (1,2)/(2,1)/(3,1) |',
    '| Печати | Неразрушимые: #0 (3,2), #1 (5,5) |',
    '| Механизм | #2 (4,4), 6 HP; уязвим до открытия |',
    '| Вход / выход | (1,1)/(1,2), сразу / (6,6)/(6,7), после задачи |',
    '| Тайник | Принудительная генерация `bForcePlacement=true`, (6,2), runtime #3; присутствует во всех вариантах |',
    '| Волна в подготовке | Приспешник, воин, маг; SpawnId 0/1/2 |',
    '| Конец раунда 2 | Приспешник, маг; SpawnId 3/4 |',
    '| Конец раунда 4 | Воин, маг; SpawnId 5/6; дальнейших волн нет |',
    '| Основная награда этажа | 0 золота; тайник — право на 30 при сохранении добычи |', '',
    'С2 сохранён отдельными ассетами в `Content/Data/Scenarios/S2`: щит — 2 урона, толчок 1, CD=0; выпад — крест 1–3, 1 урон, CD=1; '
    'огненный шар — снаряд 1–8, ромб радиуса 1, центр 2 / край 1, CD=1. Огонь задевает обе стороны и разрушаемые объекты. '
    'Скелеты: HP 1/3/2, MP 3/2/2, XP 1/3/2; урон 1/2/1; маг — мгновенный ромб 2–3. '
    'Атаки монстров используют `UnitsAndDestructibleObjects`; маг имеет профиль разрушителя. Параметры С2 не заменялись целевыми стартовыми способностями следующего этапа.', '',
    'Исправлены расхождения прежнего демонстрационного ассета: добавлен маг в первую волну, в третьей приспешник заменён магом, '
    'явно размещённый тайник заменён принудительной генерацией. Числа боевого баланса при прохождениях не менялись.', '',
    '## Как выбирались действия', '',
    '- Сосредоточенный отряд: до выполнения или провала задачи попарное манхэттенское расстояние между героями на поле не превышает 3. '
    'Общий маршрут: первая печать → тайник при выборе его посещения → вторая печать → выход. После открытия или провала герои идут к зоне самостоятельно.',
    '- Разделённый отряд: Рыцарь отвечает за первую печать, Разбойник за вторую, Маг за тайник при его посещении; иначе Маг прикрывает механизм. '
    'Приоритет угроз может откладывать взаимодействие. В журналах зафиксировано расхождение героев на 5–7 клеток.',
    '- Порядок решений: Рыцарь → Разбойник → Маг. Одинаковый детерминированный оценщик учитывает доступные перемещения, способности, взаимодействия, '
    'сохранность механизма и прогноз уже объявленных намерений. Будущий выбор AI не просматривается. Это жадная игровая политика, а не доказательство оптимальной тактики.',
    '- «Без тайника» означает отсутствие открытия и отдельного задания на тайник. Маршрут боя может проходить по соседним клеткам; сам тайник остаётся на поле.', '',
    '## Итоги', '',
    'Все десять прогонов завершены настоящим результатом этажа; во всех выжили и эвакуировались трое героев. HP в таблице: Рыцарь / Разбойник / Маг.', '',
    '| Seed | Тактика | Тайник открыт | Итог / раунд | HP механизма | HP героев | XP-пул | Живые монстры |',
    '| --: | :-- | :-- | :-- | --: | :-- | --: | --: |',
]
for m in metrics:
    run = m['run']
    tactic = 'Разделённый' if '-split-' in run else 'Сосредоточенный'
    if run.endswith('-retreat'): tactic = 'Ранний отход'
    if run.endswith('-destruction'): tactic = 'Разрушение механизма'
    report.append(f"| {m['seed']} | [{tactic}]({run}.md) | {'Да' if m['cacheOpened']=='1' else 'Нет'} | {results[m['result']]} / {m['round']} | {m['mechanismHP']}/6 | {m['finalHP']} | {int(m['XP-sixths'])/6:g} | {m['livingMonsters']} |")
report += [
    '', 'Ссылки в столбце тактики содержат **все действия по раундам**. Рядом сохранены исходные `.txt` с HP/координатами всех юнитов после каждой команды, '
    'флагами ресурсов, CD, порядком/целями намерений и назначенными клетками появлений. [Машинная сводка](summary.json), '
    '[TSV](summary.tsv), [SHA-256 ассетов и кода воспроизведения](manifest-sha256.json).', '',
    '## Ключевые эпизоды и замечания', '',
    '1. **Основной путь работает без тайника и полной зачистки.** На seed 6101 сосредоточенный отряд без тайника открыл проход в конце R3 и вышел в R4 с механизмом 3/6 HP. '
    'Остался живой монстр; волна R4 ещё только объявлена. После последнего героя бой завершился до её реализации. Это успешный выход, а не обязательная зачистка.',
    '2. **Тайник создаёт заметную цену маршрута.** На seed 6101 сосредоточенный вариант с тайником завершился в R6 вместо R4. '
    'На seed 6102 вариант без тайника вышел в R4 с механизмом 1/6; вариант с тайником потерял механизм в конце R3 при прогрессе 1/2. '
    'В R1 Маг потратил действие на тайник; в этом прохождении первая фаза намерений сняла механизму 3 HP. '
    'Выполнение задачи не было автоматически подменено поражением: все герои отступили через вход, последний — в R5. Открытый тайник остался в фактах сохранённой добычи.',
    '3. **Разделение не делает скорость гарантированной.** Seed 6102 дал выход в R5 с механизмом 6/6 и с тайником, и без него. '
    'На seed 6101 оба разделённых варианта заняли R9: Разбойник активировал вторую печать в R2, но Рыцарь из-за приоритета боя добрался до первой только в R7. '
    'Это ограничение выбранной политики, а не требование убить все волны. Механизм сохранил 6/6 HP.',
    '4. **Отдельный ранний отход:** seed 6101, R1. Рыцарь подтвердил вход из (1,2), Разбойник переместился на вход и эвакуировался, затем Маг. '
    'Итог Retreat, трое живы, печати не активированы, тайник не открыт, основная награда недоступна. Реализована только подготовительная волна.',
    '5. **Отдельное разрушение своим огнём:** seed 6101. R1: Маг (4,3) → огненный шар по (4,4), предпросмотр и факт 2 урона механизму; '
    'вражеские намерения довели его до 2 HP к R3. R3: Маг из (5,4) выбрал (0,4); снаряд перехвачен механизмом (4,4). '
    'Предпросмотр показал 2 урона и провал, факт — 0/6 HP, Failed, выход закрыт. После разрушения бой продолжился. '
    'Рыцарь и Разбойник вышли через вход в R4, Маг — в R5. Итог Retreat, трое живы. Прямого изменения HP для этого эпизода не использовалось.',
    '6. **Отложенная очередь наблюдалась в обычной игре.** Например, seed 6102 с сосредоточением и тайником: конец R2 оставил один заблокированный элемент, '
    'который был заново назначен в R3 и появился после этого раунда. Счётчик волны при этом уже был 2/3. '
    'Две записи pending при победе в R4 на других прогонах — объявленная будущая волна, а не две уже заблокированные попытки.',
    '7. **Выводы по балансу ограничены.** Два seed и одна автоматическая политика показывают рабочие маршруты и чувствительность защиты к решениям, '
    'но не доказывают оптимальность разделения или общий процент побед. Препятствия в этом контрольном поле отсутствуют; другие раскладки и ручная читаемость UMG здесь не проверялись.', '',
    '## Граница результата', '',
    'Показаны факты `FFloorResult`: HP, эвакуация, XP-пул и право на добычу. Тайник не является условием выхода. '
    'XP пока не распределялся по героям; 30 золота и экспедиционный запас не зачислялись транзакцией. Город, следующий этаж и перенос HP в настоящей экспедиции '
    'в эти проверки не входят и остаются неподключёнными. Экран результата не считается доказательством готового перехода.', '',
    '## Воспроизведение', '',
    '1. Собрать `DungeonEditor Win64 Development` для `Dungeon.uproject`.',
    '2. Запустить команду ниже; она прогонит все десять сочетаний на точном макете, не сохраняя бой пользователя.', '',
    '```powershell',
    "& 'C:/Program Files/Epic Games/UE_5.7/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' `",
    "  'D:/UnrealProjects/Dungeon/Dungeon.uproject' -unattended -nosplash -nullrhi -nosound -SCCProvider=None `",
    "  '-ExecCmds=Automation RunTests Dungeon.Playtests.ScenarioPrototype' `",
    "  '-TestExit=Automation Test Queue Empty'",
    '```', '',
    'Исходный выбор команд: [ScenarioPrototypePlaythroughSpec.cpp](../../../Source/Dungeon/Tests/ScenarioPrototypePlaythroughSpec.cpp). '
    'Журналы перезаписываются в `Saved/Playtests/ScenarioPrototype`. Штатный новый запуск `L_Battle` использует тот же профиль и варианты С2; '
    'для запуска без загрузки/записи сохранений можно передать `/Game/Maps/L_Battle?DungeonNewGame -game -DungeonNoSave`.', '',
    f'Финальная проверка: сборка успешна; полный набор Dungeon — **{test_count}/{test_count} тестов без ошибок**. '
    'Playtest является одним из этих тестов и содержит десять полных прохождений.', '',
]
replay = source / 'replay-verification.json'
if replay.exists():
    data = json.loads(replay.read_text(encoding='utf-8'))
    report += [f"Повторное воспроизведение: **{data['matched']}/{data['total']}** полных журналов побайтово совпали по SHA-256.", '']
    shutil.copy2(replay, destination / replay.name)
(destination / 'REPORT.md').write_text('\n'.join(report), encoding='utf-8')
print(destination / 'REPORT.md')
print(f'{len(metrics)} real playthroughs; {test_count} passing automation tests.')
