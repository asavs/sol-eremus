"""Project propItem.txt into private/items.inc: the item rows the item systems read (src/flyff/items.h)."""

from .play_data import _need, _uint
from .world import _cstring


def _symbols(pack):
    out = {}
    for (side, path), doc in pack.tables.items():
        if side == "server" and doc.get("category") == "definitions" and doc.get("status") == "parsed":
            for key, value in doc["data"].get("symbols", {}).items():
                out.setdefault(key, value)
    return out


def _value(symbols, value, default=0):
    if value is None or value == "" or value == "=":
        return default
    if isinstance(value, (int, float)):
        return int(value)
    if value in symbols:
        return int(_uint(symbols[value])) if not str(symbols[value]).lstrip("-").isdigit() else int(symbols[value])
    if value.lstrip("-").isdigit():
        return int(value)
    if value.startswith("0x"):
        return int(value, 16)
    return default


def item_rows(pack):
    """Every server propItem row as (id, symbol, fields) in id order."""
    sheet = pack.tables["server", "propItem.txt"]["data"]
    rows = {}
    for record in sheet["records"]:
        ident = record["key"]
        _need(ident["domain"] == "item", "invalid item row")
        rows[_uint(ident["id"])] = (ident["symbol"], dict(zip(sheet["columns"], record["values"], strict=True)))
    return [(i, *rows[i]) for i in sorted(rows)]


def prepare_items(pack):
    """Return private/items.inc."""
    symbols = _symbols(pack)
    v = lambda f, k, d=0: _value(symbols, f.get(k), d)
    lines = ["static const FfItemProp ff_item_props[] = {"]
    for ident, symbol, f in item_rows(pack):
        dst = [v(f, f"dwDestParam{i}", -1) for i in (1, 2, 3)]
        adj = [v(f, f"nAdjParamVal{i}") for i in (1, 2, 3)]
        pack_max = max(1, v(f, "dwPackMax", 1))
        job = v(f, "dwItemJob", -1)
        lines.append(
            f"  {{{ident}u,{_cstring(symbol)},{v(f, 'dwItemKind1')}u,{v(f, 'dwItemKind2')}u,{v(f, 'dwItemKind3')}u,"
            f"{job},{v(f, 'dwParts', -1)},{v(f, 'dwItemSex', -1)},{v(f, 'dwItemLV')},{v(f, 'dwCost')}u,{pack_max}u,"
            f"{v(f, 'dwEndurance')}u,{{{','.join(map(str, dst))}}},{{{','.join(map(str, adj))}}},"
            f"{v(f, 'dwSkillReady')}u,{v(f, 'dwHanded')}}},")
    lines.append("};")
    kinds = [k for k in symbols if k.startswith(("IK1_", "IK2_", "IK3_", "DST_", "PARTS_", "SEX_", "JOB_"))]
    lines += [f"#define FF_{k} {_value(symbols, k)}" for k in sorted(kinds)
              if k.replace("_", "").isalnum()]
    return "\n".join(lines) + "\n"
