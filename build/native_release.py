"""Assemble the playable native Windows directory from the user's inputs."""
import ctypes
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT/'build/native_player'
MASTER = '20240404193219.bin.e'
MASTER_HASH = '60555788242de9a0580b0d86f6d109d67bd9cabd16d7bcda9b9a99745f270778'
UNITY_FILES = (
    ('WindowsPlayer.exe', 'WindowsPlayer.exe', '4d9db0c89373dea23d8c976ef7c302910979656aacd4df86e156e6d07ddaf48d'),
    ('UnityPlayer.dll', 'UnityPlayer.dll', '2c0409bc76f3c69f741a94e0bc8c167ecab231dfc1a62f7c20e5ca8160d781d5'),
    ('Data/Resources/unity default resources', 'WindowsPlayer_Data/Resources/unity default resources',
     '28f34dd870e9ef576828fca791d86a90f932a3d6814b947dc191fbed2354b888'),
)


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream,'sha256').hexdigest()


def run(*args, **kwargs):
    subprocess.run(list(map(str, args)), check=True, **kwargs)


def module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    obj = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(obj)
    return obj


def archive_server_source(a, bunker, work, go):
    """Prepare the pinned Go module shared by Bunker's server and Archive."""
    server = bunker/'server'
    if (server/'gen/proto/gacha.pb.go').is_file() and (server/'mobile').is_dir():
        return server
    if a.no_download and not (server/'mobile').is_dir():
        raise ValueError('Supply a prepared Bunker server checkout with --bunker for an offline build')
    if a.bunker:
        # An explicitly supplied checkout belongs to the player. Generate in our cache.
        copy = work/('bunker-build-source-'+(bunker/'VERSION').read_text().strip())
        if not copy.exists():
            run('git', 'clone', '--config', 'core.autocrlf=false', '--no-hardlinks', bunker, copy)
        bunker = copy
        server = bunker/'server'
    if not (server/'mobile').is_dir():
        run('git','submodule','update','--init','--recursive', *(['--no-fetch'] if a.no_download else []), cwd=bunker)
        # Bunker runs git archive and git apply in its own subprocesses. Keep
        # their Go and embedded SQL output identical on every Windows checkout.
        git_env = os.environ.copy()
        index = int(git_env.get('GIT_CONFIG_COUNT', '0'))
        git_env.update(GIT_CONFIG_COUNT=str(index+1))
        git_env[f'GIT_CONFIG_KEY_{index}'] = 'core.autocrlf'
        git_env[f'GIT_CONFIG_VALUE_{index}'] = 'false'
        run(sys.executable, '-X', 'utf8', '-c',
            'import runpy,sys; from pathlib import Path; sys.path.insert(0,str(Path(sys.argv[1]).parent)); '
            'runpy.run_path(sys.argv[1],run_name="__main__")', bunker/'scripts/prepare.py', cwd=bunker, env=git_env)
    if not (server/'gen/proto/gacha.pb.go').is_file():
        protoc = shutil.which('protoc')
        if not protoc:
            raise ValueError('Install protoc on PATH, or supply a prepared Bunker server with --bunker')
        env = os.environ.copy()
        plugins = work/'proto-tools'
        plugins.mkdir(exist_ok=True)
        env['GOBIN'] = str(plugins)
        if a.no_download:
            env['GOPROXY'] = 'off'
            env['GOTOOLCHAIN'] = 'local'
        for name, pkg in [('protoc-gen-go','google.golang.org/protobuf/cmd/protoc-gen-go@v1.36.11'),
                          ('protoc-gen-go-grpc','google.golang.org/grpc/cmd/protoc-gen-go-grpc@v1.6.1')]:
            if not (plugins/(name+'.exe')).exists() and not shutil.which(name):
                run(go,'install',pkg,env=env)
        env['PATH'] = str(plugins)+os.pathsep+env['PATH']
        manifest = (server/'Makefile').read_text(encoding='utf-8').splitlines()
        protos, = [line.partition('=')[2].split() for line in manifest if line.startswith('PROTO_USED =')]
        run(protoc, '-I', '.', *protos, '--go_out=.', '--go_opt=module=lunar-tear/server',
            '--go-grpc_out=.', '--go-grpc_opt=module=lunar-tear/server', cwd=server, env=env)
    return server


def patch_runtime_library(image, bunker, work, cxx):
    """Apply Bunker's checked Global word patches to the input of the recompiler."""
    mobile = bunker/'android/app/src/main/cpp'
    helper = work/'bunker-library-patches.dll'
    cc = cxx.with_name(cxx.name.replace('g++','gcc'))
    run(cc, '-std=c11','-O2','-shared','-static','-I'+str(mobile),
        NATIVE/'bunker-library-patches.c', *(mobile/(name+'.c') for name in
        ('text_buffer','remain_days','gimmick_capacity','camera_edge')), '-o', helper)
    # In the SHA-verified Global ELF the executable segment is addressed at
    # its file offset. The upstream modules verify every original instruction.
    library = ctypes.CDLL(str(helper))
    try:
        apply = library.apply_bunker_library_patches
        apply.argtypes = [ctypes.POINTER(ctypes.c_ubyte)]
        apply.restype = ctypes.c_char_p
        patched = bytearray(image)
        failure = apply((ctypes.c_ubyte * len(patched)).from_buffer(patched))
        if failure:
            raise ValueError(f'Bunker code patch did not match: {failure.decode()}')
        return patched
    finally:
        # The caller can retry or remove its build directory in this process.
        from _ctypes import FreeLibrary
        FreeLibrary(library._handle)


def prepare_story_challenges(app):
    run('git', 'apply', '--no-index', '--ignore-space-change', NATIVE/'fixed-story-enemies.patch',
        cwd=app, env={**os.environ, 'GIT_CEILING_DIRECTORIES': str(app.resolve().parent)})
    shutil.copy2(NATIVE/'migrate_story_enemies.py', app)


def prepare_windows_pod_files(pods, bunker):
    # Keep the packaged Python runtime and wheels, and take the app itself
    # from the same prepared Bunker checkout as the Windows server.
    app = pods/'app'
    shutil.copytree(bunker/'android/app/src/main/python', app, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('__pycache__', '*.py[co]'))
    prepare_story_challenges(app)
    run('git', 'apply', '--no-index', '--ignore-space-change',
        NATIVE/'consumable-text-revisions.patch', NATIVE/'item-editor-owned-count.patch',
        NATIVE/'item-editor-row-layout.patch', NATIVE/'deck-builder-stage-check.patch',
        NATIVE/'deck-builder-costume-filter.patch', NATIVE/'deck-builder-portrait-index.patch',
        NATIVE/'gear-editor-grant-counts.patch', NATIVE/'gear-editor-search.patch',
        NATIVE/'memoir-editor-inventory.patch', NATIVE/'backup-snapshot-list.patch',
        NATIVE/'upgrade-manager-snapshot.patch', NATIVE/'gift-list-browsing.patch',
        NATIVE/'summon-rate-settings.patch', NATIVE/'player-selection-snapshot.patch',
        NATIVE/'karma-ability-labels.patch', NATIVE/'story-jump-selection.patch',
        NATIVE/'display-settings-parser.patch', NATIVE/'language-pack-metadata.patch',
        NATIVE/'calendar-schedule-data.patch', NATIVE/'archive-search.patch', NATIVE/'archive-templates.patch',
        NATIVE/'archive-records-data.patch', NATIVE/'archive-story-data.patch', NATIVE/'pod-database-paths.patch',
        NATIVE/'archive-index-refresh.patch', NATIVE/'archive-text-format.patch',
        NATIVE/'archive-weapon-media.patch',
        NATIVE/'archive-report-prose.patch', NATIVE/'archive-weapon-stories.patch', NATIVE/'archive-movie-catalog.patch',
        NATIVE/'archive-music-catalog.patch', NATIVE/'archive-gallery-titles.patch', NATIVE/'archive-companion-catalog.patch',
        NATIVE/'archive-model-family.patch', NATIVE/'archive-index-readiness.patch',
        NATIVE/'archive-playable-roster.patch', NATIVE/'archive-shared-models.patch',
        NATIVE/'archive-motion-labels.patch', NATIVE/'archive-schedule-entries.patch',
        NATIVE/'archive-schedule-summaries.patch', NATIVE/'archive-reference-words.patch',
        NATIVE/'archive-schedule-tab-index.patch', NATIVE/'archive-home.patch',
        NATIVE/'archive-record-batches.patch', NATIVE/'archive-art-paths.patch', NATIVE/'archive-record-text.patch',
        NATIVE/'archive-weapon-listing.patch', NATIVE/'archive-catalog-roots.patch',
        cwd=app, env={**os.environ, 'GIT_CEILING_DIRECTORIES': str(app.resolve().parent)})
    shutil.copy2(NATIVE/'pod_database.py', app)
    shutil.copy2(NATIVE/'pod_file_cache.py', app)
    shutil.copy2(NATIVE/'pod_template_cache.py', app)
    shutil.copy2(NATIVE/'archive_search.py', app/'archive/search_index.py')
    shutil.copy2(NATIVE/'_music_tracks.html', app/'archive/templates')
    shutil.copy2(NATIVE/'_schedule_entries.html', app/'archive/templates')
    shutil.copy2(NATIVE/'_record_weapons.html', app/'archive/templates')
    shutil.copy2(NATIVE/'_calendar_update_choice.html', app/'web/templates')
    version = pods/'VERSION'
    with version.open('rb') as stream:
        previous = stream.readline()
        packages = stream.read()
    if not previous.startswith(b'Bunker '):
        raise ValueError('Unexpected Pod Programs version file')
    version.write_bytes(b'Bunker '+(bunker/'VERSION').read_bytes().strip()+b'\n'+packages)
    # Windows _commit needs a writable descriptor, including when the bytes
    # were just written by copyfile. Keep Bunker's fsync before each replace.
    for name, files in [('android_patcher.py', ('backup', 'candidate')), ('android_runtime.py', ('stage',))]:
        path = app/name
        source = path.read_text(encoding='utf-8')
        updated = source
        for file in files:
            original = f'with {file}.open("rb") as handle:'
            writable = f'with {file}.open("r+b") as handle:'
            if updated.count(original) + updated.count(writable) != 1:
                raise ValueError(f'The pinned Bunker {name} file flush changed')
            updated = updated.replace(original, writable)
        if source != updated:
            path.write_text(updated, encoding='utf-8')
    add_desktop_pages(app)


def add_desktop_pages(app):
    """Give Pod Programs the desktop Display page and its links to the Archive."""
    templates = app/'web/templates'
    shutil.copy2(NATIVE/'gear-grants.js', templates/'_gear_grants.js')
    shutil.copy2(NATIVE/'desktop-display.html', templates)
    base = templates/'base.html'
    source = base.read_text(encoding='utf-8')
    anchor = '<a href="/users"'
    if anchor not in source:
        raise ValueError('The Bunker navigation template changed')
    if '<a href="/bunker/archive">' not in source:
        base.write_text(source.replace(anchor, '<a href="/bunker/archive">Archive</a>\n    '+anchor, 1),encoding='utf-8')
    patcher = templates/'patcher.html'
    patcher.write_text(patcher.read_text(encoding='utf-8').replace('"bunker-archive:" + i.ref','"/bunker/archive" + i.ref'), encoding='utf-8')


def build_windows_server(go, source, work, destination, env):
    # The pinned server keeps a file handle for lazy table reads. Windows cannot
    # replace that master while the calendar is changing, even after /pause.
    # Keep the encrypted snapshot Init already reads and decrypt the same slices.
    original = (source/'internal/masterdata/memorydb/memorydb.go').resolve()
    code = original.read_text(encoding='utf-8')
    replacements = (
        ('file *os.File', 'file *bytes.Reader'),
        ('defer func() {\n\t\tif err != nil {\n\t\t\tf.Close()\n\t\t}\n\t}()', 'defer f.Close()'),
        ('file: f, base:', 'file: bytes.NewReader(encrypted), base:'),
    )
    for before, after in replacements:
        if code.count(before) != 1:
            raise ValueError('The pinned Bunker master data reader changed')
        code = code.replace(before, after)
    patched = (work/'windows-memorydb.go').resolve()
    patched.write_text(code, encoding='utf-8')
    web = (source/'internal/service/bunker_panel_web.go').resolve()
    pages = web.read_text(encoding='utf-8')
    category = 'panel_mission|thumbnail|banner|character|weapon'
    if pages.count(category) != 1:
        raise ValueError('The pinned Bunker notice image routes changed')
    portraits = (work/'windows-notice-images.go').resolve()
    portraits.write_text(pages.replace(category, category+'|companion'), encoding='utf-8')
    quest = (source/'internal/questflow/quest.go').resolve()
    quest_flow = patched_go_files([quest, quest.with_name('scene.go')],
                                  NATIVE/'quest-finish-checkpoint.patch', work/'quest-overlay')
    rewards = quest.with_name('rewards.go')
    memoir_sale = patched_go_file(rewards, NATIVE/'memoir-sale-settings.patch', work/'quest-overlay')
    parts = web.with_name('parts.go')
    memoir_growth = patched_go_file(parts, NATIVE/'memoir-secondary-growth.patch', work/'parts-overlay')
    replay_results = patched_go_files(
        [quest.with_name('handler.go'), (source/'internal/store/bunker_quest_ext.go').resolve()],
        NATIVE/'replay-result-receipt.patch', work/'quest-overlay')
    quest_results = patched_go_files(
        [web.with_name(name) for name in ('quest_main.go', 'quest_event.go', 'quest_extra.go', 'quest_bighunt.go')],
        NATIVE/'quest-result-errors.patch', work/'quest-service-overlay')
    deck = (source/'internal/store/helpers.go').resolve()
    deck_placement = patched_go_file(deck, NATIVE/'deck-placement.patch', work/'deck-overlay')
    deck_service = web.with_name('deck.go')
    deck_copy = patched_go_file(deck_service, NATIVE/'deck-copy.patch', work/'deck-overlay')
    quest_links = deck.with_name('bunker_quest_links.go')
    linked_missions = patched_go_file(quest_links, NATIVE/'rerun-quest-missions.patch', work/'store-overlay')
    shop = (source/'internal/masterdata/shop.go').resolve()
    shop_catalog = patched_go_file(shop, NATIVE/'shop-recovery.patch', work/'shop-overlay')
    offers = shop.with_name('bunker_limited_open.go')
    shop_tables = patched_go_files([shop_catalog, offers], NATIVE/'limited-offer-tables.patch', work/'limited-offer-overlay')
    costume = web.with_name('costume.go')
    character = web.with_name('character.go')
    character_exaltation = patched_go_file(character, NATIVE/'character-exaltation.patch', work/'character-overlay')
    costume_skill = patched_go_file(costume, NATIVE/'costume-skill-purchase.patch', work/'costume-overlay')
    costume_purchases = patched_go_file(costume_skill, NATIVE/'costume-awakening-purchase.patch', work/'awakening-service-overlay')
    costume_master = shop.with_name('costume.go')
    awakening_cost = patched_go_file(costume_master, NATIVE/'costume-awakening-cost.patch', work/'awakening-master-overlay')
    details = web.with_name('bunker_gacha_details.go')
    summon_details = patched_go_file(details, NATIVE/'desktop-consumables.patch', work/'summons-overlay')
    missions = web.with_name('bunker_panel_missions.go')
    mission_names = patched_go_file(missions, NATIVE/'consumable-name-index.patch', work/'summons-overlay')
    prizes = web.with_name('bunker_prize_details.go')
    prize_details = patched_go_file(prizes, NATIVE/'summon-box-details.patch', work/'summons-overlay')
    box_reader = (source/'internal/store/sqlite/summon_box.go').resolve()
    save = box_reader.with_name('save.go')
    collections = patched_go_file(save, NATIVE/'save-collections.patch', work/'store-overlay')
    collection_reads = {
        original: patched_go_file(original, NATIVE/patch, work/'store-overlay')
        for original, patch in (
            (save.with_name('load.go'), 'collection-load.patch'),
            (save.with_name('store.go'), 'collection-store.patch'),
            (save.with_name('user.go'), 'memoir-settings-snapshot.patch'),
            (save.with_name('bunker_ext.go'), 'collection-bunker-ext.patch'),
            (deck.with_name('clone.go'), 'collection-clone.patch'),
        )
    }
    octo = (source/'internal/service/octo.go').resolve()
    static_pages = patched_go_file(octo, NATIVE/'desktop-static-pages.patch', work/'web-overlay')
    notices = web.with_name('bunker_notices.go')
    notice_pack = patched_go_file(notices, NATIVE/'notice-pack-path.patch', work/'web-overlay')
    list_bin = web.with_name('listbin.go')
    resource_index = patched_go_file(list_bin, NATIVE/'desktop-resource-index.patch', work/'web-overlay')
    mobile = (source/'mobile/server.go').resolve()
    notice_delivery = patched_go_file(mobile, NATIVE/'notice-delivery.patch', work/'web-overlay')
    notification = web.with_name('notification.go')
    header = patched_go_file(notification, NATIVE/'header-notification.patch', work/'notification-overlay')
    friends = web.with_name('bunker_friends.go')
    friend_menu = patched_go_file(friends, NATIVE/'friend-menu.patch', work/'friend-overlay')
    ladder = (source/'internal/pvp/ladder.go').resolve()
    deck_table = ladder.with_name('decktable.go')
    arena_ranks = patched_go_files([ladder, deck_table], NATIVE/'arena-rank.patch', work/'arena-overlay')
    arena = web.with_name('bunker_pvp.go')
    ranking = patched_go_files([arena_ranks[deck_table], arena], NATIVE/'arena-ranking-page.patch', work/'ranking-overlay')
    arena_state, arena_store = ladder.with_name('arena.go'), deck.with_name('bunker_ext.go')
    ranked_decks = ranking[arena_ranks[deck_table]]
    history = patched_go_files([ranking[arena], arena_state, arena_store, ranked_decks],
                               NATIVE/'arena-history.patch', work/'arena-history-overlay')
    stamped_store = patched_go_file(history[arena_store], NATIVE/'event-login-stamps.patch', work/'login-bonus-overlay')
    diff = (source/'internal/interceptor/diff.go').resolve()
    mission_tracker = diff.with_name('missions.go')
    rules = (source/'internal/missions/rules.go').resolve()
    rule_comparison = patched_go_file(rules, NATIVE/'mission-rule-comparison.patch', work/'missions-overlay')
    mission_catalog = patched_go_files(
        [rules.with_name('catalog.go'), (source/'internal/masterdata/quest.go').resolve(), rules.with_name('rules_test.go')],
        NATIVE/'mission-quest-catalog.patch', work/'mission-catalog-overlay')
    header_diff = patched_go_file(diff, NATIVE/'header-diff.patch', work/'interceptor-overlay')
    header_missions = patched_go_file(mission_tracker, NATIVE/'header-missions.patch', work/'interceptor-overlay')
    projection = (source/'internal/userdata/proj_user.go').resolve()
    mission_delta = patched_go_files([projection, projection.with_name('changed_tables.go')],
        NATIVE/'mission-delta.patch', work/'userdata-overlay')
    overlay = windows_archive_overlay(source, work, {
        original: patched, web: portraits, **quest_flow, **quest_results, **replay_results,
        rewards: memoir_sale, rewards.with_name('memoir_sale_settings_test.go'): NATIVE/'tests/memoir_sale_settings_test.go',
        parts: memoir_growth, parts.with_name('memoir_growth_test.go'): NATIVE/'tests/memoir_growth_test.go',
        web.with_name('quest_finish_service_test.go'): NATIVE/'tests/quest_finish_service_test.go',
        deck: deck_placement, deck.with_name('deck_placement_test.go'): NATIVE/'tests/deck_placement_test.go',
        deck_service: deck_copy, deck_service.with_name('deck_copy_test.go'): NATIVE/'tests/deck_copy_test.go',
        quest_links: linked_missions, deck.with_name('rerun_missions_test.go'): NATIVE/'tests/rerun_missions_test.go',
        shop: shop_tables[shop_catalog], offers: shop_tables[offers],
        web.with_name('shop_recovery_test.go'): NATIVE/'tests/shop_recovery_test.go',
        costume: costume_purchases, costume_master: awakening_cost,
        web.with_name('costume_skill_purchase_test.go'): NATIVE/'tests/costume_skill_purchase_test.go',
        character: character_exaltation,
        character.with_name('character_exaltation_test.go'): NATIVE/'tests/character_exaltation_test.go',
        details: summon_details, web.with_name('desktop_consumables.go'): NATIVE/'server/desktop_consumables.go',
        web.with_name('desktop_consumables_test.go'): NATIVE/'tests/desktop_consumables_test.go',
        missions: mission_names,
        prizes: prize_details, box_reader: NATIVE/'server/summon_box.go',
        box_reader.with_name('summon_box_test.go'): NATIVE/'tests/summon_box_test.go',
        save: collections, save.with_name('save_child_rows.go'): NATIVE/'server/save_child_rows.go',
        save.with_name('save_quest_rows.go'): NATIVE/'server/save_quest_rows.go',
        save.with_name('save_missions.go'): NATIVE/'server/save_missions.go',
        save.with_name('quest_save_test.go'): NATIVE/'tests/quest_save_test.go',
        save.with_name('save_collections_test.go'): NATIVE/'tests/save_collections_test.go',
        **collection_reads, save.with_name('save_collections.go'): NATIVE/'server/save_collections.go',
        save.with_name('memoir_settings_snapshot.go'): NATIVE/'server/memoir_settings_snapshot.go',
        save.with_name('collection_snapshot_test.go'): NATIVE/'tests/collection_snapshot_test.go',
        octo: static_pages, octo.with_name('desktop_pages.go'): NATIVE/'server/desktop_pages.go',
        octo.with_name('desktop_pages_test.go'): NATIVE/'tests/desktop_pages_test.go',
        notices: notice_pack, notices.with_name('notice_pack_path_test.go'): NATIVE/'tests/notice_pack_path_test.go',
        list_bin: resource_index, web.with_name('desktop_asset_file.go'): NATIVE/'server/desktop_asset_file.go',
        web.with_name('asset_index_test.go'): NATIVE/'tests/asset_index_test.go',
        mobile: notice_delivery,
        notification: header, box_reader.with_name('header_notification.go'): NATIVE/'server/header_notification.go',
        box_reader.with_name('header_notification_test.go'): NATIVE/'tests/header_notification_test.go',
        friends: friend_menu, box_reader.with_name('friend_menu.go'): NATIVE/'server/friend_menu.go',
        ladder: arena_ranks[ladder], deck_table: history[ranked_decks], arena: history[ranking[arena]],
        arena_state: history[arena_state], arena_store: stamped_store,
        save.with_name('event_login_stamps_test.go'): NATIVE/'tests/event_login_stamps_test.go',
        ladder.with_name('arena_history_test.go'): NATIVE/'tests/arena_history_test.go',
        ladder.with_name('arena_rank_test.go'): NATIVE/'tests/arena_rank_test.go',
        box_reader.with_name('friend_menu_test.go'): NATIVE/'tests/friend_menu_test.go',
        diff: header_diff, mission_tracker: header_missions,
        rules.with_name('rule_comparison_test.go'): NATIVE/'tests/rule_comparison_test.go',
        **mission_catalog, **mission_delta,
        **event_quest_overlays(rules.parent, work, {**mission_catalog, rules: rule_comparison}),
        projection.with_name('mission_delta_test.go'): NATIVE/'tests/mission_delta_test.go',
        diff.with_name('header_missions_test.go'): NATIVE/'tests/header_missions_test.go',
        quest.with_name('post_battle_fields_test.go'): NATIVE/'tests/post_battle_fields_test.go',
        quest.with_name('replay_deck_test.go'): NATIVE/'tests/replay_deck_test.go',
    })
    release = json.loads((ROOT/'bunker.lock.json').read_text())['bunker']['release'].removeprefix('v')
    flags = '-s -w -X lunar-tear/server/internal/bunkerversion.Version='+release
    run(go, 'build', '-trimpath', '-buildvcs=false', '-overlay='+str(overlay), '-ldflags='+flags,
        '-o', destination.resolve(), './cmd/bunker-server', cwd=source, env={**env, 'CGO_ENABLED': '0'})


def patched_go_file(original, patch, scratch):
    return patched_go_files([original], patch, scratch)[original]


def event_quest_overlays(missions, work, previous=None):
    previous = previous or {}
    sources = [previous.get(missions/name, missions/name) for name in ('rules.go', 'catalog.go', 'engine.go', 'rules_test.go')]
    patched = patched_go_files(sources, NATIVE/'event-quest-filters.patch', work/'event-quest-missions')
    return {**{missions / src.name: dest for src, dest in patched.items()},
            missions/'event_quest_filters.go': NATIVE/'server/event_quest_filters.go',
            missions/'event_quest_filters_test.go': NATIVE/'tests/event_quest_filters_test.go'}


def patched_go_files(originals, patch, scratch):
    scratch = scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    patched = {original: scratch/original.name for original in originals}
    for original, target in patched.items():
        target.write_text(original.read_text(encoding='utf-8'), encoding='utf-8', newline='\n')
    run('git', '-c', 'core.autocrlf=false', 'apply', '--no-index', patch, cwd=scratch,
        env={**os.environ, 'GIT_CEILING_DIRECTORIES': str(scratch.parent)})
    return patched


def windows_archive_overlay(source, work, extra=None):
    # Apply the same streaming verifier to the server's local imports and
    # the Archive helper's resumable HTTP imports.
    archive = (source/'mobile/archive.go').resolve()
    checked = patched_go_file(archive, NATIVE/'windows-resource-import.patch', work/'import-overlay')
    replacements = {archive: checked, archive.with_name('resource_workers_windows.go'): NATIVE/'resource_workers.go',
                    archive.with_name('resource_memory_windows.go'): NATIVE/'resource_memory_windows.go', **(extra or {})}
    overlay = (work/('windows-server-overlay.json' if extra else 'windows-archive-overlay.json')).resolve()
    overlay.write_text(json.dumps({'Replace': {str(k): str(v) for k,v in replacements.items()}}), encoding='utf-8')
    return overlay


def build_archive_helper(go, source, work, game, env):
    overlay = windows_archive_overlay(source, work)
    run(go, 'build', '-trimpath', '-overlay='+str(overlay), '-o', game/'archive-media.exe',
        NATIVE/'archive_media.go', NATIVE/'resource_archive.go', cwd=source, env=env)


def build_player_entry(cxx, original, destination, work):
    # Keep the verified Unity manifest, version information and icon groups.
    # The existing branding step still applies the APK's icons afterwards.
    resources = work/'player-resources.o'
    windres = cxx.with_name(cxx.name.replace('g++', 'windres'))
    run(windres, '-J', 'coff', '-O', 'coff', '-i', original, '-o', resources)
    # The linker embeds the output filename in the GPU-selection export table.
    entry = work/'player-entry.exe'
    run(cxx, '-std=c++17', '-O2', '-static', '-municode', '-mwindows', '-Wl,--no-insert-timestamp',
        NATIVE/'player-entry.cpp', resources, '-o', entry)
    if entry.resolve() != destination.resolve():
        shutil.copyfile(entry, destination)


def prepare(a, folder, work, server, deps, pods, bunker, cxx):
    if digest(a.master) != MASTER_HASH:
        raise ValueError(f'Expected the original Global {MASTER} ({MASTER_HASH})')
    if a.assets.suffix.lower() not in ('.7z','.zip') or not a.assets.is_file():
        raise ValueError('--assets requires a resource dump in .7z or .zip format')
    data = folder/'data'
    game = folder/'game'
    for path in (data, game, folder/'server'):
        path.mkdir(parents=True, exist_ok=True)
    for name in ('FirebaseCppApp-9_6_0.dll','grpc_csharp_ext.x64.dll'):
        shutil.copy2(deps/name, game/name)
    shutil.copy2(a.fsr_runtime, game/'amd_fidelityfx_vk.dll')
    shutil.copytree(deps/'angle', game/'angle', dirs_exist_ok=True)
    shutil.copytree(deps/'licenses', folder/'licenses', dirs_exist_ok=True)
    shutil.copy2(ROOT/'LICENSE', folder/'licenses/LICENSE.reincomp.txt')
    for name in ('fidelityfx-api', 'vulkan-headers'):
        shutil.copy2(ROOT/'third_party'/name/'LICENSE.txt', folder/'licenses'/('LICENSE.'+name+'.txt'))
    shutil.copy2(ROOT/'THIRD-PARTY.md', folder/'licenses/THIRD-PARTY.md')
    shutil.copytree(pods,folder/'pods',dirs_exist_ok=True)
    python = folder/'pods/python/python.exe'
    packages = folder/'pods/packages'
    if not (packages/'UnityPy').is_dir():
        if sys.version_info[:2] != (3,12) or sys.maxsize <= 2**32 or os.name != 'nt':
            raise ValueError('Use 64-bit Windows Python 3.12 to install the packaged converter')
        run(sys.executable, '-m', 'pip', 'install', *(['--no-index'] if a.no_download else []),
            '--no-compile', '--target', packages, 'UnityPy==1.25.4')
    run(python, '-I', '-c', 'import UnityPy; from UnityPy.export.Texture2DConverter import parse_image_data')
    run(python, '-IB', NATIVE/'prepare-common-strings.py', game/'unity-common-strings.json')
    for name in ('desktop_services.py','desktop_display.py','desktop_bundles.py','desktop_shader.py','octo_cache.py',
                 'resource_setup.py','resource-setup.html','resource-setup.css'):
        shutil.copy2(NATIVE/name,game/name)
    go = a.go or shutil.which('go')
    if not go:
        raise ValueError('Install Go or provide --go to compile the launcher, Bunker server and Archive helper')
    server_source = archive_server_source(a, bunker, work, go)
    prepare_windows_pod_files(folder/'pods',server_source.parent)
    run(python, '-IB', folder/'pods/app/pod_template_cache.py')
    shutil.copy2(a.master, data/'original-master.bin.e')
    patched = work/MASTER
    run(python,'-I','-X','utf8',folder/'pods/app/patcher/patch_masterdata.py','--input',a.master,'--output',patched)
    shutil.copy2(patched, data/'import-master.bin.e')
    imported = data/'assets'
    receipt = work/'imported-assets.json'
    source = {'master':digest(patched), 'archive':digest(a.assets), 'server':digest(server)}
    revision = imported/'assets/revisions/0'
    installed = imported/'assets/release'/MASTER
    if (not receipt.is_file() or json.loads(receipt.read_text())!=source or
            not any((revision/name).is_file() for name in ('list.bin','android/list.bin')) or
            not installed.is_file() or digest(installed)!=source['master']):
        run(server,'import','-assets',imported,'-dump',a.assets,'-master',patched)
        receipt.write_text(json.dumps(source))
    notices = imported/'notices/notices.zip'
    notices.parent.mkdir(parents=True,exist_ok=True)
    if a.notices:
        shutil.copy2(a.notices,notices)
    else:
        from portable_inputs import NOTICES, download
        pinned = work/NOTICES[0]
        if a.no_download and (not pinned.is_file() or digest(pinned)!=NOTICES[1]):
            raise ValueError('Offline builds require --notices or the pinned public pack in the build cache')
        shutil.copyfile(download(work,NOTICES),notices)
    with zipfile.ZipFile(notices) as z:
        if not json.loads(z.read('notices.json'))['notices']:
            raise ValueError('Empty notice pack')
    patch = module('bunker_game_patch',bunker/'android/tools/game_patch.py')
    with zipfile.ZipFile(a.apk) as z:
        metadata = z.read('assets/bin/Data/Managed/Metadata/global-metadata.dat')
        image = z.read('lib/arm64-v8a/libil2cpp.so')
    profile = patch.identify(image,metadata,'global')
    (work/'global-metadata.dat').write_bytes(patch.patch_metadata(metadata,profile,30000))
    patched_lib = work/'il2cpp-bunker.so'
    patched_lib.write_bytes(patch_runtime_library(patch.patch_library(image,profile,30000),bunker,work,cxx))
    del image
    # Embed the same original data and the same Bunker endpoint literals as the APK build.
    run(python,'-I',NATIVE/'package_assets.py',a.apk,folder,work/'global-metadata.dat')
    player = a.unity_player
    if not player:
        player = Path(os.environ.get('ProgramFiles','C:/Program Files'))/'Unity/Hub/Editor/2019.4.29f1/Editor/Data/PlaybackEngines/WindowsStandaloneSupport/Variations/win64_nondevelopment_il2cpp'
    for name, destination, sha in UNITY_FILES:
        if not (player/name).is_file() or digest(player/name) != sha:
            raise ValueError(f'Need Unity 2019.4.29f1 Windows IL2CPP release {name}. Set --unity-player to its directory.')
        (game/destination).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(player/name, game/destination)
    build_player_entry(cxx, player/'WindowsPlayer.exe', game/'WindowsPlayer.exe', work)
    env = os.environ.copy()
    if a.no_download:
        env.update(GOPROXY='off', GOTOOLCHAIN='local')
    packaged_server = folder/'server/bunker-server.exe'
    if a.unpinned_server:
        shutil.copy2(server, packaged_server)
    else:
        build_windows_server(go, server_source, work, packaged_server, env)
    build_archive_helper(go, server_source, work, game, env)
    run(cxx, '-std=c++17', '-O2', '-static', '-municode', '-mwindows', NATIVE/'resource-window.cpp',
        ROOT/'host/bunker_view.cpp', '-lole32', '-luuid', '-lcomdlg32', '-lshell32', '-o', game/'resource-window.exe')
    if a.launcher:
        shutil.copy2(a.launcher,folder/'reincomp.exe')
    else:
        run(go,'build','-trimpath','-o',folder/'reincomp.exe','.',cwd=ROOT/'launcher')
    run(python,'-I',NATIVE/'brand-player.py',a.apk,game/'WindowsPlayer.exe',folder/'reincomp.exe')
    return patched_lib
