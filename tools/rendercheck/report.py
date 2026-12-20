"""The render check's page: what failed, worst first, the engine's picture beside Impure's."""
import html


def write(out, rows, left, right):
    bad = sorted((r for r in rows if r["fail"]), key=lambda r: -((r["outline"] or 1) + (r["colour"] or 1)))
    groups = {}
    for r in rows:
        g = groups.setdefault((r["mod"], r["state"]), [0, 0])
        g[0] += 1
        g[1] += bool(r["fail"])
    e = html.escape
    page = ["<!doctype html><meta charset=utf-8><title>Render check</title><style>",
            "body{font:14px system-ui;background:#16181b;color:#ddd;margin:24px}table{border-collapse:collapse}",
            "td,th{padding:3px 12px;border-bottom:1px solid #333;text-align:left}.t{display:inline-block;margin:6px;",
            "padding:8px;background:#22252a;vertical-align:top}.t img{display:block;margin-top:4px;max-width:900px}",
            "</style><h1>Render check</h1><table><tr><th>mod<th>state<th>subjects<th>fail"]
    page += [f"<tr><td>{e(m)}<td>{e(s)}<td>{n}<td>{f}" for (m, s), (n, f) in groups.items()]
    page.append(f"</table><p>Each picture: {e(left)}, {e(right)}, and what differs: the outline in red, the colour in "
                "yellow.</p>")
    for r in bad:
        pic = f'<img loading=lazy src="{e(r["mod"])}/tiles/{e(r["tile"])}">' if r.get("tile") else ""
        page.append(f'<div class=t><b>{e(r["name"])}</b> {e(r["mod"])} {e(r["state"])} {e(r["variant"])}<br>'
                    f'{e(r["fail"])}{" · " + e(r["note"]) if r["note"] and r["note"] != r["fail"] else ""}{pic}</div>')
    (out / "report.html").write_text("\n".join(page))
