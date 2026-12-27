use anyhow::{bail, ensure, Context, Result};
use flate2::read::ZlibDecoder;
use rayon::prelude::*;
use serde_json::Value;
use sha2::{Digest, Sha256};
use std::fs;
use std::io::Read;
use std::path::{Path, PathBuf};
use vicerpf_core::exe::Exe;
use vicerpf_core::rpf::{Archive, Entry, FileSource, Source};
use vicerpf_core::write::{naming, plan_in_place, Change, InPlace};

const MAGIC: &[u8; 8] = b"LOGOPAK1";

fn sha_bytes(b: &[u8]) -> String {
    Sha256::digest(b).iter().map(|x| format!("{x:02x}")).collect()
}

fn sha_file(p: &Path) -> Result<String> {
    let mut f = fs::File::open(p)?;
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let n = f.read(&mut buf)?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(h.finalize().iter().map(|x| format!("{x:02x}")).collect())
}

fn text<'a>(v: &'a Value, k: &str) -> Result<&'a str> {
    v[k].as_str().with_context(|| format!("\"{k}\" missing"))
}

fn get_varint(b: &[u8], at: &mut usize) -> Result<u64> {
    let (mut v, mut s) = (0u64, 0);
    loop {
        let x = *b.get(*at).context("differences cut short")?;
        *at += 1;
        ensure!(s < 64, "bad varint");
        v |= ((x & 127) as u64) << s;
        if x < 128 {
            return Ok(v);
        }
        s += 7;
    }
}

fn apply_diff(old: &[u8], d: &[u8]) -> Result<Vec<u8>> {
    let mut at = 0;
    let size = get_varint(d, &mut at)? as usize;
    let nops = get_varint(d, &mut at)? as usize;
    ensure!(at + nops <= d.len() && size < 1 << 30, "differences cut short");
    let (ops, mut lits) = (&d[at..at + nops], &d[at + nops..]);
    let (mut p, mut follow, mut out) = (0usize, 0usize, Vec::with_capacity(size));
    loop {
        let n = get_varint(ops, &mut p)? as usize;
        ensure!(n <= lits.len(), "differences cut short");
        out.extend_from_slice(&lits[..n]);
        lits = &lits[n..];
        if p >= ops.len() {
            break;
        }
        let z = get_varint(ops, &mut p)?;
        let delta = (z >> 1) as i64 ^ -((z & 1) as i64);
        let o = usize::try_from((follow + n) as i64 + delta).context("bad place")?;
        let l = get_varint(ops, &mut p)? as usize;
        out.extend_from_slice(
            old.get(o..o.checked_add(l).context("bad place")?)
                .context("bad place")?,
        );
        follow = o + l;
    }
    ensure!(out.len() == size && lits.is_empty(), "differences do not add up");
    Ok(out)
}

struct Item {
    name: String,
    bytes: Vec<u8>,
    virt: Option<u64>,
}

fn named(exe: &Exe, a: &Archive, n: &str) -> (u64, Option<u8>, Option<u32>) {
    let (name, mut ty, h32) = naming(exe, n);
    if ty.is_none() {
        let mut m = a.entries.iter().filter(|e| e.name == name);
        if let (Some(e), None) = (m.next(), m.next()) {
            ty = e.ty;
        }
    }
    (name, ty, h32)
}

fn find<'a>(exe: &Exe, a: &'a Archive, n: &str) -> Result<&'a Entry> {
    let (name, ty, _) = named(exe, a, n);
    a.entries
        .iter()
        .find(|e| e.name == name && e.ty == ty)
        .with_context(|| format!("{}: {n} not found", a.label))
}

fn descend(exe: &Exe, top: Archive, nested: &[String]) -> Result<Archive> {
    let mut a = top;
    for n in nested {
        let e = find(exe, &a, n)?.clone();
        a = a.nested(exe, &e, n)?;
    }
    Ok(a)
}

fn nested_of(p: &Value) -> Vec<String> {
    p["nested"]
        .as_array()
        .map(|a| a.iter().filter_map(|x| x.as_str().map(String::from)).collect())
        .unwrap_or_default()
}

type Part = (u64, Vec<u8>, Vec<u8>, Vec<u64>);

fn keep_apart(parts: &mut Vec<Part>, own: Vec<Vec<u64>>) -> Result<()> {
    let spans: Vec<(u64, u64, u64)> = parts
        .iter()
        .map(|p| (p.0, p.1.len() as u64, p.2.len() as u64))
        .collect();
    for i in 1..parts.len() {
        let (o, old, _) = spans[i];
        if parts[i].3.is_empty()
            && spans
                .iter()
                .enumerate()
                .any(|(j, q)| j != i && q.0 < o + old && o < q.0 + q.2)
        {
            parts[i].3 = own[i].clone();
        }
        let inside = own
            .iter()
            .enumerate()
            .filter(|(j, _)| *j != i)
            .flat_map(|(_, s)| s)
            .filter(|s| **s > o && **s < o + old)
            .min();
        if let Some(s) = inside {
            parts[i].3 = own[i].clone();
            parts[i].1.truncate((s - o).max(16) as usize);
        }
    }
    let mut all: Vec<(Part, Vec<u64>)> = std::mem::take(parts).into_iter().zip(own).collect();
    all[1..].sort_by_key(|p| p.0 .0);
    for (i, (p, reads)) in all.iter().enumerate() {
        for (k, at) in reads.iter().enumerate() {
            let end = reads.get(k + 1).copied().unwrap_or(p.0 + p.2.len() as u64);
            let answers = |q: &Part| {
                q.3.is_empty()
                    || q.3.contains(at)
                    || (q.1.len() > 16 && *at > q.0 && *at < q.0 + q.1.len() as u64)
            };
            ensure!(answers(p), "a part does not answer one of its own reads");
            for (j, (q, _)) in all.iter().enumerate() {
                ensure!(
                    j == i || q.0 >= end || q.0 + q.2.len() as u64 <= *at || !answers(q),
                    "a part covers a read of its neighbour"
                );
            }
        }
    }
    parts.extend(all.into_iter().map(|p| p.0));
    Ok(())
}

fn join_close(a: &Archive, file: &FileSource, parts: Vec<Part>) -> Result<Vec<Part>> {
    let mut starts: Vec<u64> = a.entries.iter().map(|e| a.base + e.offset).collect();
    starts.sort_unstable();
    let mut out: Vec<Part> = Vec::new();
    let mut last = 0;
    for p in parts {
        if out.len() > 1 {
            let q = out.last_mut().unwrap();
            let end = q.0 + q.1.len() as u64;
            let stop = starts
                .get(starts.partition_point(|s| *s <= last))
                .copied()
                .unwrap_or(u64::MAX)
                .min(p.0);
            let new_end = q.0 + q.2.len() as u64;
            if p.0 >= end
                && p.0 - end < 300_000
                && new_end <= stop
                && q.1.len() > 16
                && p.1.len() > 16
            {
                q.1.extend(file.read_at(end, (p.0 - end) as usize)?);
                q.2.extend(file.read_at(new_end, (p.0 - new_end) as usize)?);
                if q.3.is_empty() {
                    q.3.push(q.0);
                }
                last = p.0;
                q.3.extend(if p.3.is_empty() { vec![p.0] } else { p.3 });
                q.1.extend(p.1);
                q.2.extend(p.2);
                continue;
            }
        }
        last = p.0;
        out.push(p);
    }
    Ok(out)
}

fn build_carpatch(
    exe: &Exe,
    archive: &Path,
    a: &Archive,
    items: Vec<Item>,
    join: bool,
) -> Result<Vec<u8>> {
    let size = fs::metadata(archive)?.len();
    let changes = items
        .into_iter()
        .map(|i| {
            let (n, ty, h32) = named(exe, a, &i.name);
            InPlace {
                change: Change {
                    name: n,
                    hash32: h32,
                    ty,
                    bytes: i.bytes,
                    raw: false,
                },
                like: None,
                virt: i.virt,
            }
        })
        .collect();
    let (toc, placed) = plan_in_place(exe, a, changes)?;
    let file = FileSource(archive.to_path_buf());
    let mut parts: Vec<Part> = vec![(a.base, file.read_at(a.base, toc.len())?, toc, vec![])];
    let mut own: Vec<Vec<u64>> = vec![vec![]];
    for p in placed {
        let at = a.base + p.offset;
        own.push(p.starts.iter().map(|s| at + s).collect());
        match p.old_stored {
            Some(o) if p.stored.len() as u64 <= o => {
                let mut new = p.stored;
                new.resize(o as usize, 0);
                parts.push((at, file.read_at(at, o as usize)?, new, vec![]));
            }
            old => {
                let o = old.unwrap_or(16) as usize;
                parts.push((
                    at,
                    file.read_at(at, o)?,
                    p.stored,
                    p.starts.iter().map(|s| at + s).collect(),
                ));
            }
        }
        let l = parts.last().unwrap();
        ensure!(
            l.0 + l.2.len() as u64 <= a.base + a.len && l.3.len() <= 4096,
            "a part does not fit its archive"
        );
    }
    keep_apart(&mut parts, own)?;
    if join {
        parts = join_close(a, &file, parts)?;
    }
    for w in parts[1..].windows(2) {
        ensure!(
            w[0].0 + w[0].1.len() as u64 <= w[1].0,
            "two parts cover the same place"
        );
    }
    ensure!(
        parts.iter().all(|p| p.3.len() <= 4096),
        "too many reads for one part"
    );
    let mut f = Vec::new();
    f.extend_from_slice(b"CARPATCH");
    for v in [2u32, 1, parts.len() as u32, 0] {
        f.extend_from_slice(&v.to_le_bytes());
    }
    f.extend_from_slice(&size.to_le_bytes());
    for (at, old, new, starts) in &parts {
        for v in [*at, old.len() as u64, new.len() as u64] {
            f.extend_from_slice(&v.to_le_bytes());
        }
        f.extend_from_slice(&(starts.len() as u32).to_le_bytes());
        f.extend_from_slice(&0u32.to_le_bytes());
        for s in starts {
            f.extend_from_slice(&s.to_le_bytes());
        }
        f.extend_from_slice(old);
        f.extend_from_slice(new);
    }
    Ok(f)
}

fn raw_carpatch(archive: &Path, places: &[(u64, usize)], mixed: &[u8]) -> Result<Vec<u8>> {
    let size = fs::metadata(archive)?.len();
    let file = FileSource(archive.to_path_buf());
    let mut f = b"CARPATCH".to_vec();
    for v in [2u32, 0, places.len() as u32, 0] {
        f.extend_from_slice(&v.to_le_bytes());
    }
    f.extend_from_slice(&size.to_le_bytes());
    let (mut used, mut end) = (0usize, 0u64);
    for &(at, len) in places {
        ensure!(
            len > 0 && at >= end && at.checked_add(len as u64).is_some_and(|e| e <= size),
            "bad place"
        );
        end = at + len as u64;
        let old = file.read_at(at, len)?;
        let m = used
            .checked_add(len)
            .and_then(|e| mixed.get(used..e))
            .context("pictures cut short")?;
        used += len;
        for v in [at, len as u64, len as u64, 0] {
            f.extend_from_slice(&v.to_le_bytes());
        }
        f.extend_from_slice(&old);
        f.extend(old.iter().zip(m).map(|(a, b)| a ^ b));
    }
    ensure!(used == mixed.len(), "pictures too long");
    Ok(f)
}

struct Pack {
    head: Value,
    data: Vec<u8>,
    blob: usize,
}

impl Pack {
    fn open(p: &Path) -> Result<Self> {
        let data = fs::read(p).with_context(|| format!("cannot read {}", p.display()))?;
        ensure!(data.len() > 16 && &data[..8] == MAGIC, "invalid logos.pak header");
        let n = u64::from_le_bytes(data[8..16].try_into()?) as usize;
        let head = serde_json::from_slice(
            data.get(16..16usize.saturating_add(n))
                .context("truncated logos.pak header")?,
        )?;
        Ok(Self {
            head,
            data,
            blob: 16 + n,
        })
    }

    fn patches(&self) -> Result<&Vec<Value>> {
        self.head["patches"].as_array().context("missing patches array")
    }

    fn packed(&self, e: &Value) -> Result<&[u8]> {
        let at = self.blob + e["at"].as_u64().context("at")? as usize;
        let len = e["len"].as_u64().context("len")? as usize;
        self.data
            .get(at..at + len)
            .context("truncated logos.pak payload")
    }
}

fn has_carpatch_files(dir: &Path) -> bool {
    let Ok(rd) = fs::read_dir(dir) else {
        return false;
    };
    rd.filter_map(|e| e.ok())
        .any(|e| {
            e.file_name()
                .to_str()
                .is_some_and(|n| !n.starts_with('.') && n.to_ascii_lowercase().ends_with(".carpatch"))
        })
}

fn sync_patches_impl(mod_dir: &Path, data_dir: &Path, title_dir: &Path) -> Result<(i32, u32)> {
    let pak_path = mod_dir.join("logos.pak");
    if !pak_path.is_file() {
        return Ok((0, 0));
    }

    let carswap_dir = data_dir.join("carswap");
    let stamp_path = carswap_dir.join(".pak-sha256");
    let pak_sha = sha_file(&pak_path)?;

    if let Ok(existing) = fs::read_to_string(&stamp_path) {
        if existing.trim() == pak_sha && has_carpatch_files(&carswap_dir) {
            return Ok((1, 0));
        }
    }

    if title_dir.as_os_str().is_empty() {
        bail!("title_dir is empty; cannot generate patch files");
    }

    let exe_path = title_dir.join("game_scarlett_master.exe");
    ensure!(exe_path.is_file(), "title executable not found in {}", title_dir.display());

    let pack = Pack::open(&pak_path)?;
    let list = pack.patches()?;
    for p in list {
        let rel = text(p, "archive")?;
        let f = title_dir.join(rel);
        let n = fs::metadata(&f)
            .with_context(|| format!("missing archive {}", f.display()))?
            .len();
        ensure!(
            Some(n) == p["size"].as_u64(),
            "archive size mismatch for {} (unsupported title build)",
            rel
        );
    }

    let exe = Exe::load(&exe_path)?;
    let tmp_dir = data_dir.join("carswap.tmp");
    let _ = fs::remove_dir_all(&tmp_dir);
    fs::create_dir_all(&tmp_dir)?;

    let res: Result<()> = list.par_iter().try_for_each(|p| {
        let out = text(p, "out")?;
        ensure!(
            Path::new(out).components().count() == 1 && out.ends_with(".carpatch"),
            "invalid patch name {out}"
        );
        let archive = title_dir.join(text(p, "archive")?);
        let bytes = if !p["places"].is_null() {
            let places: Vec<(u64, usize)> = serde_json::from_value(p["places"].clone())?;
            let mut d = Vec::new();
            ZlibDecoder::new(pack.packed(&p["entries"][0])?).read_to_end(&mut d)?;
            let c = raw_carpatch(&archive, &places, &d)?;
            ensure!(sha_bytes(&c) == text(p, "sha")?, "{out}: sha mismatch");
            c
        } else {
            let a = descend(&exe, Archive::open(&exe, &archive)?, &nested_of(p))?;
            let mut items = Vec::new();
            for e in p["entries"].as_array().context("no entries")? {
                let name = text(e, "name")?;
                let old = a.read(&exe, find(&exe, &a, name)?)?;
                ensure!(sha_bytes(&old) == text(e, "old")?, "{name}: old sha mismatch");
                let mut d = Vec::new();
                ZlibDecoder::new(pack.packed(e)?).read_to_end(&mut d)?;
                let new = apply_diff(&old, &d)?;
                ensure!(sha_bytes(&new) == text(e, "new")?, "{name}: new sha mismatch");
                items.push(Item {
                    name: name.into(),
                    bytes: new,
                    virt: e["virt"].as_u64(),
                });
            }
            let c = build_carpatch(&exe, &archive, &a, items, p["join"] == true)?;
            ensure!(sha_bytes(&c) == text(p, "sha")?, "{out}: sha mismatch");
            c
        };
        fs::write(tmp_dir.join(out), bytes)?;
        Ok(())
    });

    if let Err(err) = res {
        let _ = fs::remove_dir_all(&tmp_dir);
        return Err(err);
    }

    fs::write(tmp_dir.join(".pak-sha256"), format!("{pak_sha}\n"))?;

    let old_dir = data_dir.join("carswap.old");
    let _ = fs::remove_dir_all(&old_dir);
    if carswap_dir.exists() {
        fs::rename(&carswap_dir, &old_dir)?;
    }
    if let Err(err) = fs::rename(&tmp_dir, &carswap_dir) {
        if old_dir.exists() {
            let _ = fs::rename(&old_dir, &carswap_dir);
        }
        return Err(err.into());
    }
    let _ = fs::remove_dir_all(&old_dir);

    Ok((2, list.len() as u32))
}

unsafe fn slice_to_path(ptr: *const u8, len: usize) -> Option<PathBuf> {
    if ptr.is_null() || len == 0 {
        return None;
    }
    let bytes = unsafe { std::slice::from_raw_parts(ptr, len) };
    let s = std::str::from_utf8(bytes).ok()?;
    Some(PathBuf::from(s))
}

pub unsafe extern "C" fn sync_patches(
    mod_dir_ptr: *const u8,
    mod_dir_len: usize,
    data_dir_ptr: *const u8,
    data_dir_len: usize,
    title_dir_ptr: *const u8,
    title_dir_len: usize,
    out_count: *mut u32,
    err_buf: *mut u8,
    err_cap: usize,
) -> i32 {
    let outcome = std::panic::catch_unwind(|| -> i32 {
        let Some(mod_dir) = (unsafe { slice_to_path(mod_dir_ptr, mod_dir_len) }) else {
            return 0;
        };
        let Some(data_dir) = (unsafe { slice_to_path(data_dir_ptr, data_dir_len) }) else {
            return -1;
        };
        let title_dir = unsafe { slice_to_path(title_dir_ptr, title_dir_len) }.unwrap_or_default();

        match sync_patches_impl(&mod_dir, &data_dir, &title_dir) {
            Ok((code, count)) => {
                if !out_count.is_null() {
                    unsafe { *out_count = count };
                }
                code
            }
            Err(e) => {
                if !err_buf.is_null() && err_cap > 0 {
                    let msg = format!("{e:#}");
                    let bytes = msg.as_bytes();
                    let n = bytes.len().min(err_cap - 1);
                    unsafe {
                        std::ptr::copy_nonoverlapping(bytes.as_ptr(), err_buf, n);
                        *err_buf.add(n) = 0;
                    }
                }
                -1
            }
        }
    });
    outcome.unwrap_or(-1)
}
