"""Project propItem.txt into private/items.inc: the item rows the item systems read (src/flyff/items.h)."""

from .play_data import _need, _uint, mover_drop_items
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


def item_rows(pack, side="server"):
    """Every propItem row of one side as (id, symbol, fields) in id order."""
    sheet = pack.tables[side, "propItem.txt"]["data"]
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
    s = lambda n: n - (1 << 32) if n >= 1 << 31 else n
    lines = ["static const FfItemProp ff_item_props[] = {"]
    for ident, symbol, f in item_rows(pack):
        dst = [v(f, f"dwDestParam{i}", -1) for i in (1, 2, 3)]
        adj = [v(f, f"nAdjParamVal{i}") for i in (1, 2, 3)]
        pack_max = max(1, v(f, "dwPackMax", 1))
        job = v(f, "dwItemJob", -1)
        # IsItemRedyTime reads 0 and NULL_ID alike as no ready time (Mover.cpp:8579-8583)
        ready = v(f, "dwSkillReadyType")
        ready = 0 if ready in (-1, 0xFFFFFFFF) else ready
        speed = f.get("dwAttackSpeed")
        speed = float(speed) if isinstance(speed, (int, float)) else 0.0
        # ProjectCmn.cpp:447-450 reads three independent floats before the flight limit.
        flight = [float(f[k]) if f.get(k) not in (None, "=", "") else 0.0
                  for k in ("fFlightSpeed", "fFlightLRAngle", "fFlightTBAngle")]
        # a named Blinkwing's destination: x, y, z and angle (DoUseItemBlinkWing, MoverSkill.cpp:1836-1845)
        order = [s(v(f, f"dwItemAtkOrder{i}")) for i in (1, 2, 3, 4)]
        lines.append(
            f"  {{{ident}u,{_cstring(symbol)},{v(f, 'dwItemKind1')}u,{v(f, 'dwItemKind2')}u,{v(f, 'dwItemKind3')}u,"
            f"{job},{v(f, 'dwParts', -1)},{v(f, 'dwItemSex', -1)},{v(f, 'dwItemLV')},{v(f, 'dwCost')}u,{pack_max}u,"
            f"{v(f, 'dwEndurance')}u,{{{','.join(map(str, dst))}}},{{{','.join(map(str, adj))}}},"
            f"{v(f, 'dwSkillReady')}u,{s(v(f, 'dwHanded', -1))},{s(v(f, 'dwLimitLevel1', -1))},"
            f"{s(v(f, 'dwAbilityMin'))},{s(v(f, 'dwAbilityMax'))},{s(v(f, 'dwExclusive', -1))},"
            f"{s(v(f, 'dwCircleTime', -1))},{1 if v(f, 'bPermanence') == 1 else 0},{ready}u,"
            f"{s(v(f, 'dwWeaponType'))},{s(v(f, 'dwAddSkillMin'))},{s(v(f, 'dwAddSkillMax'))},{speed!r}f,"
            f"{','.join(f'{n!r}f' for n in flight)},{s(v(f, 'dwFlightLimit', -1))},"
            f"{{{','.join(map(str, order))}}}}},")
    lines.append("};")
    # GetActiveHandItemProp's empty hand (Mover.cpp:2930-2954)
    hand = [ident for ident, symbol, _ in item_rows(pack) if symbol == "II_WEA_HAN_HAND"]
    _need(len(hand) == 1, "propItem has no II_WEA_HAN_HAND")
    lines.append(f"#define FF_II_WEA_HAN_HAND {hand[0]}u")
    # a named wing's dwWeaponType names its world; the server hosts Madrigal alone
    _need("WI_WORLD_MADRIGAL" in symbols, "defineWorld.h has no WI_WORLD_MADRIGAL")
    lines.append(f"#define FF_WI_WORLD_MADRIGAL {_value(symbols, 'WI_WORLD_MADRIGAL')}")
    kinds = [k for k in symbols if k.startswith(("IK1_", "IK2_", "IK3_", "DST_", "PARTS_", "SEX_", "JOB_", "HD_"))]
    lines += [f"#define FF_{k} {_value(symbols, k)}" for k in sorted(kinds)
              if k.replace("_", "").isalnum()]
    return "\n".join(lines) + "\n"


MAX_VENDOR_INVENTORY = 100


def _swap_sort(seq, less):
    """The in-place exchange sort Project.cpp:4609 and Mover.cpp ProcessRegenItem use; not stable."""
    seq = list(seq)
    for j in range(len(seq) - 1):
        for k in range(j + 1, len(seq)):
            if less(seq[k], seq[j]):
                seq[j], seq[k] = seq[k], seq[j]
    return seq


def vendor_stock(pack, side="server"):
    """{npc key: {tab: [(item id, symbol, count)]}} following CProject::OnAfterLoadPropItem,
    CMover::GenerateVendorItem and CMover::ProcessRegenItem (Mover.cpp:1327, 4591)."""
    symbols = _symbols(pack)
    v = lambda f, k, d=0: _value(symbols, f.get(k), d)
    props = []
    for ident, symbol, f in item_rows(pack, side):
        props.append(dict(id=ident, symbol=symbol, kind1=v(f, "dwItemKind1"), kind3=v(f, "dwItemKind3", -1),
                          rare=v(f, "dwItemRare", -1) & 0xFFFFFFFF, shop=v(f, "dwShopAble", -1),
                          job=v(f, "dwItemJob", -1), pack=max(1, v(f, "dwPackMax", 1))))
    kinds = {}
    for p in props:
        if p["kind3"] != -1:
            kinds.setdefault(p["kind3"], []).append(p)
    ranges = {}
    for k3, ary in kinds.items():
        ary[:] = _swap_sort(ary, lambda a, b: a["rare"] < b["rare"])
        span, rare = {}, None
        for j, p in enumerate(ary):
            if p["rare"] != rare:
                rare = p["rare"]
                if rare != 0xFFFFFFFF:
                    span[rare] = [j, j]
            elif rare != 0xFFFFFFFF:
                span[rare][1] = j
        ranges[k3] = span
    out = {}
    records = pack.tables["server", "character.inc"]["data"]["records"]
    tabs = {}
    for r in records:
        if r["op"] in ("AddVendorItem", "AddVenderItem"):
            tabs.setdefault(r["blockPath"][0], {}).setdefault(r["fields"]["slot"], []).append(r["fields"])
    for npc, slots in tabs.items():
        for slot, specs in sorted(slots.items()):
            chosen = []
            for spec in specs:
                k3, job = _uint(spec["kind3"]["id"]), int(spec["job"]["id"])
                span = ranges.get(k3, {})
                lo = next((span[j][0] for j in range(spec["uniqueMin"], spec["uniqueMax"] + 1) if j in span), -1)
                hi = next((span[j][1] for j in range(spec["uniqueMax"], spec["uniqueMin"] - 1, -1) if j in span), -1)
                if lo < 0 or len(chosen) >= MAX_VENDOR_INVENTORY:
                    continue
                for p in kinds[k3][lo:hi + 1]:
                    if p["shop"] == -1 or p["shop"] == 0xFFFFFFFF or (job != -1 and p["job"] != job):
                        continue
                    if len(chosen) >= MAX_VENDOR_INVENTORY:
                        break
                    chosen.append(p)
            chosen = _swap_sort(chosen, lambda a, b: a["kind1"] < b["kind1"] or
                                (a["kind1"] == b["kind1"] and a["rare"] < b["rare"]))
            out.setdefault(npc, {})[slot] = [(p["id"], p["symbol"], p["pack"]) for p in chosen]
    return out


def prepare_shops(pack):
    """The FfShopItem rows of every vendor, in display order."""
    lines = ["static const FfShopItem ff_shop_items[] = {"]
    for npc, tabs in sorted(vendor_stock(pack).items()):
        for tab, items in sorted(tabs.items()):
            lines += [f"  {{{_cstring(npc)},{tab},{ident}u,{count}}}," for ident, _symbol, count in items]
    return "\n".join(lines + ["};"]) + "\n"


def prepare_item_icons(pack, selection, textures):
    '''Return (private/icons.inc, original refs, appended texture keys): the colour-keyed 32x32 icon of every item a
    Flaris player can hold here (CItemBase::GetTexture, Item.cpp:114) by server id, indices continuing textures.'''
    from .quests import load_quests

    icons = pack.catalog("media")["icons"]["items"]
    client = {symbol: ident for ident, symbol, _ in item_rows(pack, "client")}
    server = {ident: symbol for ident, symbol, _ in item_rows(pack)}
    wanted = {ident for tabs in vendor_stock(pack).values() for items in tabs.values() for ident, _s, _c in items}
    wanted |= {ident for ident, _symbol in mover_drop_items(pack, selection["gameplay"]["movers"])}
    quests, _sources, quest_drops = load_quests(pack)
    for q in quests.values():
        for key in ("begin_items", "begin_not", "end_one", "end_items", "rewards"):
            wanted |= {row[3] for row in q[key]}
        wanted |= {i for i, _n in q["add_items"]} | {i for i, _n in q["remove_items"]}
    wanted |= {row[3] for row in quest_drops}
    base, local, refs, rows = len(textures), {}, set(), []
    for ident in sorted(i for i in wanted if i in server):
        cid = client.get(server[ident])
        row = icons.get(str(cid)) if cid is not None else None
        if not row:
            continue
        ref = row["asset"]
        _need(ref.endswith(".png"), "item icon is not a PNG output")
        key = pack.key(ref)
        refs.add(ref.removeprefix("flyff-local/"))
        local.setdefault(key, base + len(local))
        rows.append(f"  {{{ident}u,{local[key]}u}},")
    return "\n".join(["static const FfItemIcon ff_item_icons[] = {", *(rows or ["  {0},"]), "};",
                      f"enum {{ FF_ITEM_ICON_COUNT = {len(rows)} }};", ""]), refs, list(local)
