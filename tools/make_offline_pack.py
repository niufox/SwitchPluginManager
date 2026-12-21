#!/usr/bin/env python3
"""Switch Plugin Manager — PC 端离线包生成工具（3.5）

用法（在仓库根目录）：
    python3 tools/make_offline_pack.py                 # 全部 28 个条目
    python3 tools/make_offline_pack.py --token ghp_xxx # 提高 GitHub API 配额（可选）
    python3 tools/make_offline_pack.py --proxy http://127.0.0.1:7897
    python3 tools/make_offline_pack.py --only sys-patch,Sphaira --out offline_pack

流程：从 source/strings.cpp 解析 kDb（不写死仓库名）→ 逐个 GET releases/latest →
按 asset_hint 挑选资产（优先 .nro / .zip）→ 下载到 offline/<条目>/ → 计算 sha256 →
生成 manifest.json + README.txt → 打包 offline_pack.zip。下载失败的条目记录在 manifest 的 errors 中，不中断其它条目。
不依赖第三方库（urllib + zipfile）。
"""
import argparse
import hashlib
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
import zipfile

API = "https://api.github.com"
UA = "SwitchPluginManager-offline-pack/3.5"


def parse_kdb(path):
    txt = open(path, encoding="utf-8").read()
    start = txt.find("DbEntry kDb[] = {")
    end = txt.find("const int kDbCount", start)
    block = txt[start:end]
    pat = re.compile(
        r'\{\s*"([^"]+)",\s*"([^"]+)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",\s*"([^"]*)",'
        r'[\s\S]*?RGB24\(\s*\d+\s*,\s*\d+\s*,\s*\d+\s*\),\s*"([^"]*)"\s*\}'
    )
    out = []
    for m in pat.finditer(block):
        out.append({
            "key": m.group(1), "name": m.group(2), "repo": m.group(3),
            "latest": m.group(4), "date": m.group(5), "url": m.group(6),
            "asset_hint": m.group(7),
        })
    return out


def make_opener(proxy):
    handlers = []
    if proxy:
        handlers.append(urllib.request.ProxyHandler({"http": proxy, "https": proxy}))
    return urllib.request.build_opener(*handlers)


def http_json(opener, url, token):
    hdr = {"User-Agent": UA, "Accept": "application/vnd.github+json"}
    if token:
        hdr["Authorization"] = "Bearer " + token
    req = urllib.request.Request(url, headers=hdr)
    with opener.open(req, timeout=30) as r:
        return json.loads(r.read().decode("utf-8", "ignore"))


def pick_asset(assets, hint):
    """按 asset_hint 选资产：包含 hint > .nro > .zip > 第一个可下载项。"""
    have = [a for a in assets if a.get("browser_download_url")]
    if not have:
        return None
    h = (hint or "").lower()
    if h:
        for a in have:
            if h in (a.get("name") or "").lower():
                return a
    for ext in (".nro", ".zip"):
        for a in have:
            if (a.get("name") or "").lower().endswith(ext):
                return a
    return have[0]


def download(opener, url, dest, token):
    hdr = {"User-Agent": UA}
    if token and url.startswith(API + "/"):
        hdr["Authorization"] = "Bearer " + token
    req = urllib.request.Request(url, headers=hdr)
    tmp = dest + ".part"
    h = hashlib.sha256()
    n = 0
    with opener.open(req, timeout=180) as r, open(tmp, "wb") as f:
        while True:
            chunk = r.read(65536)
            if not chunk:
                break
            f.write(chunk)
            h.update(chunk)
            n += len(chunk)
    os.replace(tmp, dest)
    return n, h.hexdigest()


def safe_name(s):
    return re.sub(r"[^A-Za-z0-9._-]+", "_", s).strip("_") or "item"


def main():
    ap = argparse.ArgumentParser(description="Build an offline plugin pack for Switch Plugin Manager")
    ap.add_argument("--source", default="source/strings.cpp", help="path to strings.cpp (kDb)")
    ap.add_argument("--out", default="offline_pack", help="output directory")
    ap.add_argument("--zip", action="store_true", help="also create <out>.zip")
    ap.add_argument("--token", default=os.environ.get("GITHUB_TOKEN", ""), help="GitHub token (optional)")
    ap.add_argument("--proxy", default=os.environ.get("HTTPS_PROXY", ""), help="HTTP(S) proxy, e.g. http://127.0.0.1:7897")
    ap.add_argument("--only", default="", help="comma separated name/repo/key substrings to include")
    ap.add_argument("--skip-download", action="store_true", help="only resolve latest releases, do not download assets")
    args = ap.parse_args()

    if not os.path.isfile(args.source):
        # 允许从任意目录调用：回退到脚本上一级的 source/strings.cpp
        alt = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "source", "strings.cpp")
        if os.path.isfile(alt):
            args.source = alt
        else:
            print("strings.cpp not found:", args.source, file=sys.stderr)
            return 2

    items = parse_kdb(args.source)
    if not items:
        print("no kDb entries parsed from", args.source, file=sys.stderr)
        return 2
    if args.only:
        keys = [k.strip().lower() for k in args.only.split(",") if k.strip()]
        items = [it for it in items if any(k in (it["name"] + " " + it["repo"] + " " + it["key"]).lower() for k in keys)]
    print(f"kDb entries: {len(items)}")

    opener = make_opener(args.proxy or None)
    os.makedirs(args.out, exist_ok=True)
    manifest = {"tool": UA, "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()), "items": [], "errors": []}

    for i, it in enumerate(items, 1):
        repo = it["repo"]
        entry = dict(it, tag="", published="", asset="", file="", size=0, sha256="", download_url="", status="")
        if not repo:
            entry["status"] = "skipped (no GitHub repo)"
            manifest["items"].append(entry)
            print(f"[{i}/{len(items)}] {it['name']}: skip (no repo)")
            continue
        try:
            rel = http_json(opener, f"{API}/repos/{repo}/releases/latest", args.token)
            entry["tag"] = rel.get("tag_name") or it["latest"]
            entry["published"] = (rel.get("published_at") or "")[:10]
            asset = pick_asset(rel.get("assets") or [], it["asset_hint"])
            if not asset:
                entry["status"] = "no downloadable asset"
                manifest["errors"].append({"repo": repo, "error": "no downloadable asset"})
                manifest["items"].append(entry)
                print(f"[{i}/{len(items)}] {it['name']}: no asset")
                continue
            entry["asset"] = asset.get("name") or ""
            entry["download_url"] = asset.get("browser_download_url") or ""
            if args.skip_download:
                entry["status"] = "resolved (not downloaded)"
                manifest["items"].append(entry)
                print(f"[{i}/{len(items)}] {it['name']}: {entry['tag']} -> {entry['asset']} (skip download)")
                continue
            folder = os.path.join(args.out, safe_name(it["name"]))
            os.makedirs(folder, exist_ok=True)
            dest = os.path.join(folder, safe_name(entry["asset"]))
            size, sha = download(opener, entry["download_url"], dest, args.token)
            entry.update(file=os.path.relpath(dest, args.out).replace("\\", "/"), size=size, sha256=sha, status="ok")
            manifest["items"].append(entry)
            print(f"[{i}/{len(items)}] {it['name']}: {entry['tag']} -> {entry['asset']} ({size} B, sha256 {sha[:12]})")
        except urllib.error.HTTPError as e:
            entry["status"] = f"HTTP {e.code}"
            manifest["errors"].append({"repo": repo, "error": f"HTTP {e.code}"})
            manifest["items"].append(entry)
            print(f"[{i}/{len(items)}] {it['name']}: HTTP {e.code}")
            if e.code in (403, 429):
                print("  rate limited — stop early; retry later or pass --token", file=sys.stderr)
                break
        except Exception as e:  # noqa: BLE001
            entry["status"] = f"error: {e}"
            manifest["errors"].append({"repo": repo, "error": str(e)})
            manifest["items"].append(entry)
            print(f"[{i}/{len(items)}] {it['name']}: error: {e}")

    with open(os.path.join(args.out, "manifest.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)

    lines = ["Switch Plugin Manager 离线包", "生成时间 (UTC): " + manifest["generated_at"], ""]
    lines.append("用法：把本目录整体复制到 SD 卡（例如 sdmc:/switch/PluginManager/offline/），")
    lines.append("在 Switch 上按对应条目手动解压/复制：.nro 放 switch/，.ovl 放 switch/.overlays/，")
    lines.append("contents/ 类系统模块解压到 atmosphere/contents/（TID 即目录名）。")
    lines.append("")
    for e in manifest["items"]:
        if e["status"] == "ok":
            lines.append(f"- {e['name']}  {e['tag']}  {e['asset']}  {e['size']} B  sha256={e['sha256']}")
        else:
            lines.append(f"- {e['name']}  ({e['status']})")
    if manifest["errors"]:
        lines.append("")
        lines.append("失败条目：")
        for er in manifest["errors"]:
            lines.append(f"- {er['repo']}: {er['error']}")
    with open(os.path.join(args.out, "README.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")

    if args.zip:
        zname = args.out.rstrip("/\\") + ".zip"
        if os.path.exists(zname):
            os.remove(zname)
        with zipfile.ZipFile(zname, "w", zipfile.ZIP_DEFLATED) as z:
            for root, _, files in os.walk(args.out):
                for fn in files:
                    p = os.path.join(root, fn)
                    z.write(p, os.path.join(os.path.basename(args.out), os.path.relpath(p, args.out)))
        print("zip:", zname, os.path.getsize(zname), "bytes")

    ok = sum(1 for e in manifest["items"] if e["status"] == "ok")
    print(f"done: {ok}/{len(items)} downloaded, {len(manifest['errors'])} errors, manifest: {os.path.join(args.out, 'manifest.json')}")
    return 0


if __name__ == "__main__":
    sys.exit(main())