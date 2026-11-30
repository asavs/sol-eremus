"""Read a trusted, quiescent US-v15 conversion tree. Never resolve source IDs as paths."""

from collections.abc import Mapping
from copy import deepcopy
from dataclasses import dataclass
import hashlib
import json
import math
import os
from pathlib import Path
import re
import stat
import unicodedata


SCHEMA = "sol-eremus.flyff-local/"
PREFIX = "flyff-local/"
CATALOGS = {kind: f"catalogs/{kind}.json" for kind in ("worlds", "models", "media", "tables")}
MAX_JSON = 256 << 20
MAX_ENTRIES = 1_000_000
_RESERVED = re.compile(r"(?:con|prn|aux|nul|com[1-9]|lpt[1-9])(?:\..*)?", re.I | re.ASCII)


def _require(ok, message):
    if not ok:
        raise ValueError(message)


def relative_ref(ref):
    _require(isinstance(ref, str) and 0 < len(ref) <= 4096, "invalid output path")
    for part in ref.split("/"):
        if not part or part.endswith((" ", ".")) or _RESERVED.fullmatch(part):
            raise ValueError(f"unsafe path component in {ref!r}")
    if any(ord(c) < 32 or ord(c) == 127 or 0xd800 <= ord(c) <= 0xdfff
           or c in ':\\<>|"*?#%' for c in ref):
        raise ValueError(f"unsafe output path: {ref!r}")
    return ref


def _read_json(path):
    def unique(pairs):
        obj = dict(pairs)
        _require(len(obj) == len(pairs), f"duplicate JSON key: {path}")
        return obj

    def number(token):
        n = float(token)
        _require(math.isfinite(n), f"nonfinite JSON number: {path}")
        return n

    _require(path.stat().st_size <= MAX_JSON, f"JSON too large: {path}")
    with path.open("rb") as f:
        raw = f.read(MAX_JSON + 1)
    _require(len(raw) <= MAX_JSON, f"JSON too large: {path}")
    try:
        return json.loads(raw.decode("utf8"), object_pairs_hook=unique,
                          parse_constant=number, parse_float=number)
    except (UnicodeError, RecursionError, json.JSONDecodeError) as exc:
        raise ValueError(f"invalid UTF-8 JSON: {path}") from exc


def _tree(root):
    _require(not root.is_symlink() and root.is_dir(), "pack root is not a real directory")
    pending, files, names = [root], {}, set()
    while pending:
        with os.scandir(pending.pop()) as entries:
            for entry in entries:
                path = Path(entry.path)
                ref = relative_ref(path.relative_to(root).as_posix())
                folded = unicodedata.normalize("NFC", ref).casefold()
                _require(folded not in names, f"case/Unicode collision: {ref}")
                names.add(folded)
                _require(len(names) <= MAX_ENTRIES, "pack has too many entries")
                mode = entry.stat(follow_symlinks=False).st_mode
                if stat.S_ISDIR(mode):
                    pending.append(path)
                else:
                    _require(stat.S_ISREG(mode), f"symlink or non-regular file: {ref}")
                    files[ref] = path
    return files


def _signature(st):
    return st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns


def _catalog(path, kind):
    doc = _read_json(path)
    _require(isinstance(doc, dict) and doc.get("schema") == SCHEMA + kind + "/v1",
             f"invalid {kind} schema: {path}")
    return doc


_SHEET_DOMAINS = {"items": "item", "movers": "mover", "skills": "skill", "skillRanks": "skillRank",
                  "controls": "control", "motions": "motion", "partySkills": "partySkill",
                  "legacyKarma": "karmaGrade"}

_ORDERED_DATA = {
    "definitions": ("literal-id-map", "symbols", dict),
    "locale": ("local-text-by-key", "strings", dict),
    "destinationLabels": ("local-text-by-key", "strings", dict),
    "helpText": ("formatted-ui-text-lines", "lines", list),
    "dialogueStrings": ("indexed-lines-not-dialogue-graph", "lines", list),
    "jobs": ("typed-job-coefficients", "records", list),
    "worldRegions": ("typed-rgn-regions-and-respawns", "records", list),
    "soundDeclarations": ("ordered-audio-id-file-pairs", "records", list),
    "itemSummons": ("literal-summon-declarations", "records", list),
    "archivalPropertyCsv": ("archival-csv-not-authoritative", "records", list),
    "inertLua": ("inert-lua-token-stream", "declarations", list),
}


def _table_data(row, path):
    shard = _catalog(path, "table")
    _require(all(shard.get(k) == row[k] for k in ("source", "path", "category")),
             f"table shard provenance mismatch: {path}")
    data = shard["data"]
    _require(isinstance(data, dict), f"invalid table data: {path}")
    category = row["category"]
    semantics = row["semantics"]
    if category in _SHEET_DOMAINS:
        _require(semantics == "typed-fields", f"table semantics disagree with category: {path}")
        columns = data["columns"]
        _require(isinstance(columns, list) and columns and isinstance(data["originalColumns"], list)
                 and len(columns) == len(data["originalColumns"])
                 and all(isinstance(c, str) for c in columns + data["originalColumns"]),
                 f"invalid table columns: {path}")
        records = data["records"]
        _require(isinstance(records, list) and len(records) == row["count"], f"bad row count: {path}")
        line = 0
        for record in records:
            n, key, values, refs = (record[k] for k in ("line", "key", "values", "references"))
            _require(type(n) is int and line < n and isinstance(values, list)
                     and len(values) == len(columns) and isinstance(refs, dict)
                     and key == refs.get("dwID", refs.get("nGrade"))
                     and key["domain"] == _SHEET_DOMAINS[category], f"bad table row: {path}")
            for ref in (key, *refs.values()):
                _require(isinstance(ref, dict) and isinstance(ref.get("domain"), str)
                         and (type(ref["id"]) is int or
                              (ref["id"] is None and isinstance(ref.get("symbol"), str))),
                         f"invalid typed reference on line {n}: {path}")
            line = n
    elif category in _ORDERED_DATA:
        expected, field, container = _ORDERED_DATA[category]
        _require(semantics == expected and isinstance(data.get(field), container)
                 and len(data[field]) == row["count"], f"bad {category} table data: {path}")
    if semantics in ("ordered-tokens", "ordered-tokens-and-selected-fields", "inert-lua-token-stream"):
        _require(isinstance(data.get("tokens"), list) and all(isinstance(t, str) for t in data["tokens"]),
                 f"malformed token table: {path}")
    if category == "inertLua":
        _require(data.get("interpreted") is False, f"invalid inert Lua data: {path}")
    return data


class _Tables(Mapping):
    def __init__(self, pack, rows):
        self._pack = pack
        self._rows = rows

    def __len__(self):
        return len(self._rows)

    def __iter__(self):
        return iter(self._rows)

    def __getitem__(self, identity):
        row = deepcopy(self._rows[identity])
        if row["status"] == "parsed":
            row["data"] = _table_data(row, self._pack.path(row["asset"]))
        return row


@dataclass(frozen=True)
class _Verified:
    manifest: dict
    catalogs: dict
    tables: dict
    signatures: dict


class Pack:
    """verify() checks membership/integrity; deep format validation is a separate cook gate."""

    def __init__(self, root):
        root = Path(root).absolute()
        self._root = root.parent.resolve() / root.name
        self._state = None

    @property
    def root(self):
        return self._root

    def _verified(self):
        _require(self._state is not None, "verify the pack before accessing it")
        return self._state

    @property
    def manifest(self):
        return deepcopy(self._verified().manifest)

    @property
    def catalogs(self):
        return deepcopy(self._verified().catalogs)

    def catalog(self, kind):
        docs = self._verified().catalogs
        _require(isinstance(kind, str) and kind in docs, f"unknown root catalog: {kind!r}")
        return deepcopy(docs[kind])

    @property
    def summary(self):
        verified = self._verified()
        files = verified.manifest["files"]
        return {"files": len(files), "catalogs": len(verified.catalogs),
                "coverage": verified.manifest["coverage"]["state"],
                "gltf_files": sum(ref.lower().endswith((".gltf", ".glb")) for ref in files)}

    @property
    def tables(self):
        return _Tables(self, self._verified().tables)

    def verify(self):
        self._state = None
        try:
            self._state = self._verify()
        except (OSError, KeyError, IndexError, TypeError, AttributeError, OverflowError) as exc:
            raise ValueError(f"malformed or unreadable pack: {exc}") from exc
        return self

    def _verify(self):
        paths = _tree(self.root)
        _require("manifest.json" in paths, "missing manifest.json")
        manifest = _read_json(paths.pop("manifest.json"))
        _require(isinstance(manifest, dict) and manifest.get("schema") == SCHEMA + "v1"
                 and manifest.get("profile") == "US-v15" and manifest.get("loader_prefix") == PREFIX,
                 "unknown manifest version, profile or prefix")
        _require(manifest.get("catalogs") == CATALOGS, "missing, extra or redirected catalog")
        files = manifest["files"]
        _require(isinstance(files, dict), "invalid manifest file map")
        for ref in files:
            relative_ref(ref)
        _require(files.keys() == paths.keys(), "manifest and actual file set differ")
        signatures = {}
        for ref, path in paths.items():
            expected = files[ref]
            _require(isinstance(expected, dict) and set(expected) == {"bytes", "sha256"}
                     and type(expected["bytes"]) is int and expected["bytes"] >= 0
                     and isinstance(expected["sha256"], str) and re.fullmatch("[a-f0-9]{64}", expected["sha256"]),
                     f"invalid manifest file record: {ref}")
            with path.open("rb") as stream:
                before = os.fstat(stream.fileno())
                _require(before.st_size == expected["bytes"], f"size mismatch: {ref}")
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
                _require(digest == expected["sha256"], f"hash mismatch: {ref}")
                signatures[ref] = _signature(before)
                _require(signatures[ref] == _signature(os.fstat(stream.fileno())), f"file changed: {ref}")

        docs = {kind: _catalog(paths[ref], kind) for kind, ref in CATALOGS.items()}
        coverage = manifest["coverage"]
        partial = coverage["state"] == "partial"
        reasons = coverage["reasons"]
        _require((partial or coverage["state"] == "accounted") and isinstance(reasons, list)
                 and bool(reasons) == partial and all(isinstance(r, dict) and
                 all(isinstance(r.get(k), str) and r[k].strip() for k in ("scope", "reason")) for r in reasons),
                 "invalid coverage state or reasons")
        _require(partial or not (coverage.get("unresolved") or coverage.get("unbound_world_models")),
                 "accounted pack declares unresolved inputs")
        allowed = {*CATALOGS.values(), "catalogs/inventory.json"}
        if "inventory" in coverage:
            ref = "catalogs/inventory.json"
            _require(coverage["inventory"] == ref, "redirected inventory")
            _require(isinstance(_catalog(paths[ref], "inventory")["records"], list), "invalid inventory records")
        for field, kind in (("effectsCatalog", "effects"), ("aseCatalog", "ase")):
            if field in docs["models"]:
                ref = f"catalogs/{kind}.json"
                _require(docs["models"][field] == ref, f"redirected {field}")
                _catalog(paths[ref], kind)
                allowed.add(ref)
        if docs["media"].get("uiCatalog") is not None:
            ref = "catalogs/ui.json"
            _require(docs["media"]["uiCatalog"] == ref, "redirected uiCatalog")
            _catalog(paths[ref], "ui")
            allowed.add(ref)
        _require(all(not ref.startswith("catalogs/") or ref in allowed for ref in paths),
                 "unexpected file in catalogs/")
        for kind, shapes in (
            ("worlds", {"registry": dict, "terrain": dict, "worlds": list}),
            ("models", {"bindings": dict, "meshes": dict, "skeletons": dict, "clips": dict}),
            ("media", {"images": dict, "audio": dict, "atlases": dict, "cursorGroups": list,
                       "cues": dict, "defaultTables": dict}),
            ("tables", {"files": list}),
        ):
            for k, typ in shapes.items():
                _require(isinstance(docs[kind].get(k), typ), f"invalid {kind}.{k}")

        rows = {}
        for row in docs["tables"]["files"]:
            source, source_path = row["source"], row["path"]
            identity = source, source_path
            relative_ref(source_path)
            _require(source in ("server", "client") and identity not in rows and
                     isinstance(row["category"], str) and row["category"].strip()
                     and isinstance(row["semantics"], str) and row["semantics"].strip()
                     and type(row["count"]) is int and row["count"] >= 0, "invalid table entry")
            if row["status"] == "unsupported":
                _require(row.get("asset") is None and row["count"] == 0 and row["semantics"] == "not-parsed",
                         "unsupported table declares parsed data")
            else:
                ref = relative_ref(row["asset"])
                _require(row["status"] == "parsed" and ref in paths and ref.lower().endswith(".json"),
                         f"invalid table output: {ref}")
                _table_data(row, paths[ref])
            rows[identity] = row
        return _Verified(manifest, docs, rows, signatures)

    def path(self, ref):
        verified = self._verified()
        relative_ref(ref)
        _require(ref in verified.signatures, f"not a verified pack output: {ref}")
        path = self.root / ref
        try:
            _require(path.resolve(strict=True) == path and _signature(path.stat()) == verified.signatures[ref],
                     f"output changed since verification: {ref}")
            with path.open("rb") as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
            _require(digest == verified.manifest["files"][ref]["sha256"], f"output changed since verification: {ref}")
        except (OSError, RuntimeError) as exc:
            raise ValueError(f"output missing or redirected: {ref}") from exc
        return path

    def key(self, ref):
        relative_ref(ref)
        _require(ref in self._verified().signatures, f"not a verified pack output: {ref}")
        return PREFIX + ref

    def json(self, ref):
        return _read_json(self.path(ref))
