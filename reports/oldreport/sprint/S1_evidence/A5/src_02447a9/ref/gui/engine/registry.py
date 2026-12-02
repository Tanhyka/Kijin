"""Atomic settings-backed registrations. Metadata is learned by async probe."""
import ctypes
import ctypes.wintypes
import json, os
from pathlib import Path
from PyQt6.QtCore import QSettings

ORG_NAME = 'ColongphuongGUI'
APP_NAME = 'ColongphuongGUI'


def system_hardware_summary():
    """Return (logical_cpus, total_ram_mb) for host hardware auto-tuning."""
    cpus = max(1, int(os.cpu_count() or 1))
    ram_mb = 8192
    if os.name == 'nt':
        try:
            class _MEMORYSTATUSEX(ctypes.Structure):
                _fields_ = [
                    ('dwLength', ctypes.wintypes.DWORD),
                    ('dwMemoryLoad', ctypes.wintypes.DWORD),
                    ('ullTotalPhys', ctypes.c_uint64),
                    ('ullAvailPhys', ctypes.c_uint64),
                    ('ullTotalPageFile', ctypes.c_uint64),
                    ('ullAvailPageFile', ctypes.c_uint64),
                    ('ullTotalVirtual', ctypes.c_uint64),
                    ('ullAvailVirtual', ctypes.c_uint64),
                    ('ullAvailExtendedVirtual', ctypes.c_uint64),
                ]
            mem = _MEMORYSTATUSEX(dwLength=ctypes.sizeof(_MEMORYSTATUSEX))
            if ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(mem)):
                ram_mb = max(512, int(mem.ullTotalPhys // (1024 * 1024)))
        except Exception:
            pass
    return cpus, ram_mb


def recommended_engine_options(option_definitions=None, *, preset: str = 'solo'):
    """Compute hardware-optimal options clamped to an engine's option_definitions."""
    cpus, ram_mb = system_hardware_summary()
    reserve = 2 if cpus >= 6 else (1 if cpus >= 2 else 0)
    usable = max(1, cpus - reserve)

    preset = (preset or 'solo').lower()
    if preset == 'arena':
        threads = max(1, usable // 2)
        hash_mb = 256 if ram_mb < 12000 else 512
        depth = 32
    elif preset == 'eco':
        threads = max(1, min(4, usable // 2))
        hash_mb = 128
        depth = 16
    else:  # 'solo' / Physical-core optimal (avoids 100% HT saturation on analysis)
        threads = max(1, cpus // 2)
        hash_mb = 256 if ram_mb < 8000 else (512 if ram_mb < 24000 else 1024)
        depth = 32

    desired = {'Threads': int(threads), 'Hash': int(hash_mb), 'Depth': int(depth)}
    defs = option_definitions if isinstance(option_definitions, dict) else {}
    if not defs:
        return desired

    result = {}
    for key, val in desired.items():
        if key in defs and isinstance(defs[key], dict):
            lo = int(defs[key].get('min', 1))
            hi = int(defs[key].get('max', val))
            result[key] = max(lo, min(hi, int(val)))
    return result

def settings():
    path = os.environ.get('CLP_SETTINGS_FILE')
    if not path:
        from .session import data_dir
        directory = data_dir()
        directory.mkdir(parents=True, exist_ok=True)
        path = str(directory / 'preferences.ini')
    s = QSettings(path, QSettings.Format.IniFormat)
    if not os.environ.get('CLP_SETTINGS_FILE') and not s.allKeys():
        legacy = QSettings(ORG_NAME, APP_NAME)
        for key in legacy.allKeys():
            s.setValue(key, legacy.value(key))
        s.sync()
    s.setAtomicSyncRequired(True)
    return s

def _find_homei_candidates():
    candidates = []
    repo_root = Path(__file__).resolve().parents[2]
    base_dirs = [
        repo_root / "CLP_engine" / "Homei" / "Engine release",
        repo_root / "CLP_engine" / "Homei" / "baselines",
        repo_root / "CLP_engine" / "Homei" / "HomeiEngine" / "build" / "Engine release",
    ]
    seen_dirs = set()
    for d in base_dirs:
        if d.is_dir():
            key = os.path.normcase(str(d.resolve()))
            if key in seen_dirs:
                continue
            seen_dirs.add(key)
            for p in sorted(d.glob("*.exe"), key=lambda x: x.stem.lower(), reverse=True):
                if p.is_file() and p not in candidates:
                    candidates.append(p)
    for bf in [
        repo_root / "CLP_engine" / "Homei" / "HomeiEngine" / "build" / "homei.exe",
        Path(r"E:\all-code\Code1\CLP_engine\Homei\HomeiEngine\build\homei.exe"),
    ]:
        if bf.is_file() and bf not in candidates:
            candidates.append(bf)
    json_path = repo_root / "ColongphuongGUI_train" / "engines.json"
    if json_path.is_file():
        try:
            cfg = json.loads(json_path.read_text(encoding='utf-8'))
            exe = Path(cfg.get('executable', ''))
            if exe.is_file() and exe not in candidates:
                candidates.append(exe)
        except Exception:
            pass
    return candidates


def _migrate_old_workspace_path(raw_path: str, repo_root: Path) -> str:
    """Remap legacy E:\\code5 / D:\\code5 engine paths into the current workspace root when present."""
    if not raw_path or raw_path == 'builtin://clp_core_cli':
        return raw_path
    norm = raw_path.replace('/', '\\')
    for prefix in ('E:\\code5\\', 'D:\\code5\\'):
        if norm.lower().startswith(prefix.lower()):
            rel = norm[len(prefix):]
            for base in (repo_root, repo_root / "CLP_engine", Path(r"E:\all-code\Code1")):
                candidate = base / Path(rel)
                if candidate.is_file():
                    return str(candidate.resolve())
    return raw_path

def load():
    raw = settings().value('engines/list', '[]')
    try:
        entries = json.loads(raw) if isinstance(raw, str) else []
    except (ValueError, TypeError):
        entries = []
    result = [dict(e) for e in entries if isinstance(e, dict)]
    modified = False
    repo_root = Path(__file__).resolve().parents[2]

    # Auto-normalize moved workspace paths and generic "Homei" names
    deduped = []
    seen_real_paths = {}
    for e in result:
        p = e.get('path', '')
        if p and p != 'builtin://clp_core_cli':
            migrated = _migrate_old_workspace_path(p, repo_root)
            if migrated != p:
                e['path'] = migrated
                p = migrated
                modified = True

        if p == 'builtin://clp_core_cli' and e.get('name') in ('CLP C++ Engine', 'CLP C++ Engine V1'):
            e['name'] = 'CLP C++ Engine V1 (Heuristic)'
            e['engine_name'] = 'CLP C++ Engine V1 (Heuristic)'
            modified = True
        elif p and p != 'builtin://clp_core_cli':
            p_obj = Path(p)
            stem = p_obj.stem
            cur_name = e.get('name', '')
            if stem and (cur_name == 'Homei' or cur_name.startswith('Homei [') or not cur_name) and stem.lower() != 'homei':
                e['name'] = stem
                e['engine_name'] = stem
                modified = True
            if (not e.get('author') or e.get('author') == 'Unknown') and 'homei' in stem.lower():
                e['author'] = 'Homei Team'
                modified = True
            if 'homei' in stem.lower():
                defs = e.setdefault('option_definitions', {})
                opts = e.setdefault('options', {})
                if 'Threads' not in defs:
                    defs['Threads'] = {'type': 'spin', 'default': 1, 'min': 1, 'max': 32}
                    opts.setdefault('Threads', 1)
                    modified = True
                if 'Hash' not in defs:
                    defs['Hash'] = {'type': 'spin', 'default': 64, 'min': 1, 'max': 2048}
                    opts.setdefault('Hash', 64)
                    modified = True

        if p and p != 'builtin://clp_core_cli':
            key = (os.path.normcase(p), tuple(e.get('args', []) or []))
            if key in seen_real_paths:
                prev_idx = seen_real_paths[key]
                prev_e = deduped[prev_idx]
                # Keep the richer entry (more option_definitions / configured options)
                if len(e.get('option_definitions', {}) or {}) > len(prev_e.get('option_definitions', {}) or {}):
                    deduped[prev_idx] = e
                modified = True
                continue
            seen_real_paths[key] = len(deduped)
        deduped.append(e)
    result = deduped

    # Auto-discover Homei if not in list
    registered_paths = {os.path.normcase(e.get('path', '')) for e in result if Path(e.get('path', '')).is_file()}
    for h in _find_homei_candidates():
        if os.path.normcase(str(h)) not in registered_paths:
            stem_name = h.stem
            opt_defs = {
                'Depth': {'type': 'spin', 'default': 32, 'min': 1, 'max': 32},
                'Nodes': {'type': 'spin', 'default': 50000000, 'min': 1, 'max': 50000000},
                'MultiPV': {'type': 'spin', 'default': 1, 'min': 1, 'max': 5},
                'Threads': {'type': 'spin', 'default': 1, 'min': 1, 'max': 32},
                'Hash': {'type': 'spin', 'default': 64, 'min': 1, 'max': 2048},
                'OwnBook': {'type': 'spin', 'default': 1, 'min': 0, 'max': 1},
            }
            if stem_name.lower() >= 'homei_v4-5':
                opt_defs['BookDepth'] = {'type': 'spin', 'default': 18, 'min': 0, 'max': 32}
                opt_defs['BookRandom'] = {'type': 'spin', 'default': 1, 'min': 0, 'max': 1}
                opt_defs['BookFile'] = {'type': 'string', 'default': ''}
            if 'nnue' in stem_name.lower() or stem_name.lower() >= 'homei_v4-6':
                opt_defs['UseNNUE'] = {'type': 'spin', 'default': 1, 'min': 0, 'max': 1}
                opt_defs['NNUEFile'] = {'type': 'string', 'default': ''}
            homei_entry = {
                'id': f"homei-{h.stem.lower()}",
                'name': stem_name,
                'engine_name': stem_name,
                'author': 'Homei Team',
                'version': '1.0',
                'kind': 'CLP-EP v1',
                'path': str(h.resolve()),
                'args': [],
                'protocol': 'clp-ep/1',
                'capabilities': {'search': ['legal', 'infinite'], 'clocks': ['movetime'], 'control': ['stop']},
                'options': {'Depth': 32, 'Nodes': 50000000, 'MultiPV': 1, 'Threads': 1, 'Hash': 64},
                'option_definitions': opt_defs,
            }
            result.insert(0, homei_entry)
            registered_paths.add(os.path.normcase(str(h)))
            modified = True
            break

    if modified:
        try:
            save(result)
        except Exception:
            pass
    return result

def playable(entry):
    if not isinstance(entry, dict):
        return False
    p = entry.get('path', '')
    if p == 'builtin://clp_core_cli':
        return True
    if not p or not Path(p).is_file():
        return False
    caps = entry.get('capabilities', {})
    search_caps = caps.get('search', [])
    return entry.get('protocol') in ('clp-ep/1', 'clp-ep 1') and ('legal' in search_caps or not search_caps)

def save(entries):
    if not isinstance(entries, list):
        raise ValueError('Registry list required')
    s = settings()
    s.setValue('engines/list', json.dumps(entries, ensure_ascii=False))
    s.sync()
    if s.status() != QSettings.Status.NoError:
        raise OSError('Engine registry atomic sync failed')

def register(metadata, path, args=None, options=None, old=None):
    path = str(Path(path).resolve())
    args = list(args or [])
    if not Path(path).is_file() or any(not isinstance(a, str) or len(a) > 1024 or '\x00' in a for a in args):
        raise ValueError('Invalid executable/arguments')
    metadata = dict(metadata or {})
    metadata.setdefault('protocol', 'clp-ep/1')
    metadata.setdefault('author', 'Homei Team')
    metadata.setdefault('version', '1.0')
    metadata.setdefault('kind', 'CLP-EP v1')

    # Priority: explicit name/engine_name in metadata -> executable stem -> handshake name
    chosen_name = metadata.get('name') or metadata.get('engine_name') or Path(path).stem
    if chosen_name.lower() == 'homei' and path != 'builtin://clp_core_cli':
        stem = Path(path).stem
        if stem and stem.lower() != 'homei':
            chosen_name = stem
    metadata['name'] = chosen_name
    metadata['engine_name'] = chosen_name

    if metadata.get('protocol') not in ('clp-ep/1', 'clp-ep 1') or not all(isinstance(metadata.get(k), str) and metadata[k] for k in ('name', 'author', 'version', 'kind')):
        raise ValueError('Verified CLP metadata required')
    values = dict(options or {})
    for name, value in values.items():
        definition = metadata.get('options', {}).get(name)
        if not isinstance(definition, dict):
            raise ValueError('Invalid engine option ' + name)
        otype = definition.get('type', 'spin')
        if otype == 'spin':
            if type(value) != int or not definition['min'] <= value <= definition['max']:
                raise ValueError('Invalid engine option ' + name)
        elif otype == 'check':
            if not (isinstance(value, bool) or (type(value) is int and value in (0, 1))):
                raise ValueError('Invalid engine option ' + name)
        elif otype == 'string':
            if not isinstance(value, str) or '\n' in value or '\r' in value or '\x00' in value:
                raise ValueError('Invalid engine option ' + name)
        else:
            raise ValueError('Invalid engine option ' + name)
    entry = {**metadata, 'name': chosen_name, 'engine_name': chosen_name, 'path': path, 'args': args, 'option_definitions': metadata.get('options', {}), 'options': values, 'configured_options': values}
    entries = load()
    match = next((i for i, e in enumerate(entries) if os.path.normcase(e.get('path', '')) == os.path.normcase(path) and e.get('args', []) == args), None)
    if old is not None:
        index = next((i for i, e in enumerate(entries) if (e.get('id') == old.get('id') if old.get('id') else e == old)), None)
        if index is not None:
            if match is not None and match != index:
                raise ValueError('Duplicate executable and arguments')
            match = index
    import uuid
    entry['id'] = entries[match].get('id', str(uuid.uuid4())) if match is not None else str(uuid.uuid4())
    entry['engine_name'] = chosen_name
    entry['name'] = chosen_name
    if any(i != match and e.get('name') == entry['name'] for i, e in enumerate(entries)):
        entry['name'] = f"{chosen_name} [{entry['id'][:8]}]"
    if match is None:
        entries.append(entry)
    else:
        entries[match] = entry
    save(entries)
    return entry

def remove(entry_id):
    save([e for e in load() if e.get('id') != entry_id])
