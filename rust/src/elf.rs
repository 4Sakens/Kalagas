//! Reads an AArch64 shared library: memory image, relocations, symbols and function ranges.
use std::collections::{BTreeMap, BTreeSet};

pub type Res<T> = Result<T, String>;

pub struct Symbol {
    pub name: String,
    pub value: u64,
    pub defined: bool,
    pub func: bool,
    pub weak: bool,
}

pub enum Reloc {
    /// Write image base + value at `at`.
    Relative { at: u64, value: u64 },
    /// Write the address of import `index` + addend at `at`.
    Import { at: u64, index: usize, addend: i64 },
    /// A thread-local variable's descriptor (TLSDESC): its offset in this library's block.
    Tls { at: u64, offset: u64 },
}

pub struct Elf {
    /// Everything the library maps, from address 0, with zero-filled parts included.
    pub image: Vec<u8>,
    /// Executable address ranges.
    pub code: Vec<(u64, u64)>,
    pub symbols: Vec<Symbol>,
    pub imports: Vec<String>,
    /// Imports the library can live without: it checks whether their address is null.
    pub optional: BTreeSet<usize>,
    pub relocs: Vec<Reloc>,
    /// GOT slot to import index, used to see through PLT stubs.
    pub slots: BTreeMap<u64, usize>,
    /// Function start to end, from unwind data.
    pub ranges: BTreeMap<u64, u64>,
    pub init: Vec<u64>,
    /// Relocated pointers that land in code: vtables, callbacks, jump targets.
    pub pointers: BTreeSet<u64>,
    /// Where execution continues after a C++ exception: catch blocks and clean-ups.
    pub pads: BTreeSet<u64>,
    /// Thread-local data: address, bytes with content, total bytes.
    pub tls: (u64, u64, u64),
}

fn bytes<const N: usize>(b: &[u8], at: u64) -> Res<[u8; N]> {
    let at = usize::try_from(at).map_err(|_| "offset too large")?;
    at.checked_add(N)
        .and_then(|end| b.get(at..end))
        .map(|s| s.try_into().unwrap())
        .ok_or_else(|| format!("the file ends before offset {at:#x}; it may be damaged or packed"))
}
pub fn u16_at(b: &[u8], at: u64) -> Res<u16> {
    Ok(u16::from_le_bytes(bytes(b, at)?))
}
pub fn u32_at(b: &[u8], at: u64) -> Res<u32> {
    Ok(u32::from_le_bytes(bytes(b, at)?))
}
pub fn u64_at(b: &[u8], at: u64) -> Res<u64> {
    Ok(u64::from_le_bytes(bytes(b, at)?))
}
fn text(b: &[u8], at: u64) -> Res<String> {
    let rest = b.get(at as usize..).ok_or("a name lies outside the file")?;
    let end = rest.iter().position(|&c| c == 0).ok_or("unterminated name")?;
    Ok(String::from_utf8_lossy(&rest[..end]).into_owned())
}

struct Sleb<'a> {
    b: &'a [u8],
    at: usize,
}
impl Sleb<'_> {
    fn byte(&mut self) -> Res<u8> {
        self.at += 1;
        self.b.get(self.at - 1).copied().ok_or_else(|| "damaged unwind data".into())
    }
    fn fixed<const N: usize>(&mut self) -> Res<u64> {
        let mut v = [0; 8];
        v[..N].copy_from_slice(&bytes::<N>(self.b, self.at as u64)?);
        self.at += N;
        Ok(u64::from_le_bytes(v))
    }
    fn unsigned(&mut self) -> Res<u64> {
        let (mut v, mut shift) = (0, 0);
        loop {
            let c = self.byte()?;
            if shift < 64 {
                v |= ((c & 0x7f) as u64) << shift;
            }
            shift += 7;
            if c & 0x80 == 0 {
                return Ok(v);
            }
        }
    }
    /// An encoded pointer, absolute or relative to itself.
    fn pointer(&mut self, enc: u8) -> Res<Option<u64>> {
        let here = self.at as u64;
        let v = match enc & 15 {
            0 | 4 | 12 => self.fixed::<8>()?,
            3 => self.fixed::<4>()?,
            11 => self.fixed::<4>()? as i32 as u64,
            _ => return Ok(None),
        };
        Ok(match enc >> 4 & 7 {
            _ if v == 0 => Some(0),
            0 => Some(v),
            1 => Some(here.wrapping_add(v)),
            _ => None,
        })
    }
    fn next(&mut self) -> Res<i64> {
        let (mut v, mut shift) = (0i64, 0);
        loop {
            let c = *self.b.get(self.at).ok_or("packed relocations are cut short")?;
            self.at += 1;
            if shift < 64 {
                v |= ((c & 0x7f) as i64) << shift;
            }
            shift += 7;
            if c & 0x80 == 0 {
                if shift < 64 && c & 0x40 != 0 {
                    v |= -1 << shift;
                }
                return Ok(v);
            }
        }
    }
}

const MAX_IMAGE: u64 = 1 << 30;

impl Elf {
    pub fn parse(f: &[u8]) -> Res<Elf> {
        if f.get(..4) != Some(b"\x7fELF") {
            return Err("not an ELF file".into());
        }
        if f.get(4..6) != Some(&[2, 1]) || u16_at(f, 18)? != 183 {
            return Err("only 64-bit ARM (arm64-v8a) libraries can be lifted".into());
        }
        let (phoff, phsize, phnum) = (u64_at(f, 32)?, u16_at(f, 54)? as u64, u16_at(f, 56)? as u64);
        let (mut image, mut code, mut dynamic, mut eh) = (Vec::new(), Vec::new(), None, None);
        let mut tls = (0, 0, 0);
        for i in 0..phnum {
            let p = phoff + i * phsize;
            let (kind, flags) = (u32_at(f, p)?, u32_at(f, p + 4)?);
            let (off, va, fsz, msz) = (u64_at(f, p + 8)?, u64_at(f, p + 16)?, u64_at(f, p + 32)?, u64_at(f, p + 40)?);
            match kind {
                1 => {
                    let end = va
                        .checked_add(msz)
                        .filter(|&e| e <= MAX_IMAGE && fsz <= msz)
                        .ok_or("the library maps an unreasonable amount of memory")?;
                    if image.len() < end as usize {
                        image.resize(end as usize, 0);
                    }
                    let src = off
                        .checked_add(fsz)
                        .and_then(|e| f.get(off as usize..e as usize))
                        .ok_or("a segment lies outside the file")?;
                    image[va as usize..(va + fsz) as usize].copy_from_slice(src);
                    if flags & 1 != 0 {
                        code.push((va, va + fsz));
                    }
                }
                2 => dynamic = Some((va, msz)),
                7 if fsz <= msz && msz <= MAX_IMAGE => tls = (va, fsz, msz),
                0x6474_e550 => eh = Some(va),
                _ => {}
            }
        }
        let mut elf = Elf {
            image,
            code,
            symbols: vec![],
            imports: vec![],
            optional: BTreeSet::new(),
            relocs: vec![],
            slots: BTreeMap::new(),
            ranges: BTreeMap::new(),
            init: vec![],
            pointers: BTreeSet::new(),
            pads: BTreeSet::new(),
            tls,
        };
        if let Some((va, size)) = dynamic {
            elf.dynamic(va, size)?;
        }
        if let Some(va) = eh {
            elf.unwind(va)?;
        }
        Ok(elf)
    }

    pub fn is_code(&self, a: u64) -> bool {
        a & 3 == 0 && self.code.iter().any(|&(s, e)| a >= s && a < e)
    }

    pub fn word(&self, a: u64) -> Res<u32> {
        u32_at(&self.image, a)
    }

    fn dynamic(&mut self, va: u64, size: u64) -> Res<()> {
        let mut tags = BTreeMap::new();
        for p in (va..va + size).step_by(16) {
            let (tag, val) = (u64_at(&self.image, p)?, u64_at(&self.image, p + 8)?);
            if tag == 0 {
                break;
            }
            tags.entry(tag).or_insert(val);
        }
        let get = |t: u64| tags.get(&t).copied();
        let (Some(symtab), Some(strtab)) = (get(6), get(5)) else { return Ok(()) };

        let mut rela = vec![]; // (offset, type, symbol, addend)
        let mut table = |image: &[u8], at: u64, len: u64| -> Res<()> {
            for p in (at..at.saturating_add(len)).step_by(24) {
                let info = u64_at(image, p + 8)?;
                rela.push((u64_at(image, p)?, info as u32, (info >> 32) as u32, u64_at(image, p + 16)? as i64));
            }
            Ok(())
        };
        if let (Some(at), Some(len)) = (get(7), get(8)) {
            table(&self.image, at, len)?;
        }
        if let (Some(at), Some(len)) = (get(23), get(2)) {
            table(&self.image, at, len)?;
        }
        if let (Some(at), Some(len)) = (get(0x6000_0011), get(0x6000_0012)) {
            let packed = self
                .image
                .get(at as usize..(at + len) as usize)
                .ok_or("packed relocations lie outside the image")?;
            unpack(packed, &mut rela)?;
        }
        for (a, s) in [(36, 35), (0x6fff_e000, 0x6fff_e001)] {
            if let (Some(at), Some(len)) = (get(a), get(s)) {
                self.relr(at, len)?;
            }
        }

        // The symbol table has no length of its own. The string table normally follows it directly.
        let used = rela.iter().map(|r| r.2 as u64 + 1).max().unwrap_or(0);
        let hashed = match (get(4), get(0x6fff_fef5)) {
            (Some(h), _) => u32_at(&self.image, h + 4)? as u64,
            (_, Some(h)) => self.gnu_hash_len(h)?,
            _ => 0,
        };
        for i in 0..used.max(hashed) {
            let p = symtab + i * 24;
            let (name, info, shndx) = (u32_at(&self.image, p)?, u32_at(&self.image, p + 4)? as u8, u16_at(&self.image, p + 6)?);
            self.symbols.push(Symbol {
                name: text(&self.image, strtab + name as u64)?,
                value: u64_at(&self.image, p + 8)?,
                defined: shndx != 0,
                func: matches!(info & 15, 2 | 10),
                weak: info >> 4 == 2,
            });
        }

        let mut index = BTreeMap::new();
        for (at, kind, sym, addend) in rela {
            match kind {
                0 => {}
                1027 => self.relative(at, addend as u64)?,
                257 | 1025 | 1026 => {
                    let s = self.symbols.get(sym as usize).ok_or("a relocation names a missing symbol")?;
                    if s.defined {
                        let value = s.value.wrapping_add(addend as u64);
                        self.relative(at, value)?;
                    } else {
                        let next = self.imports.len();
                        let name = s.name.clone();
                        let i = *index.entry(name.clone()).or_insert(next);
                        if i == next {
                            self.imports.push(name);
                            if s.weak {
                                self.optional.insert(i);
                            }
                        }
                        self.slots.insert(at, i);
                        self.relocs.push(Reloc::Import { at, index: i, addend });
                    }
                }
                1031 => {
                    let value = self.symbols.get(sym as usize).map_or(0, |s| s.value);
                    let offset = value.wrapping_add(addend as u64);
                    self.relocs.push(Reloc::Tls { at, offset });
                }
                other => eprintln!("warning: relocation type {other} at {at:#x} is not supported"),
            }
        }
        if let (Some(at), Some(len)) = (get(25), get(27)) {
            // The array was filled in by relocations, so read their targets.
            for p in (at..at + len).step_by(8) {
                let v = u64_at(&self.image, p)?;
                if self.is_code(v) {
                    self.init.push(v);
                }
            }
        }
        if let Some(v) = get(12) {
            self.init.insert(0, v);
        }
        Ok(())
    }

    fn relative(&mut self, at: u64, value: u64) -> Res<()> {
        let slot = self.image.get_mut(at as usize..at as usize + 8).ok_or("a relocation lies outside the image")?;
        slot.copy_from_slice(&value.to_le_bytes());
        if self.is_code(value) {
            self.pointers.insert(value);
        }
        self.relocs.push(Reloc::Relative { at, value });
        Ok(())
    }

    fn relr(&mut self, at: u64, len: u64) -> Res<()> {
        let mut next = 0u64;
        for p in (at..at + len).step_by(8) {
            let e = u64_at(&self.image, p)?;
            let mut fix = |a: u64| -> Res<()> {
                let v = u64_at(&self.image, a)?;
                self.relative(a, v)
            };
            if e & 1 == 0 {
                fix(e)?;
                next = e + 8;
            } else {
                for bit in 1..64 {
                    if e >> bit & 1 != 0 {
                        fix(next + (bit - 1) * 8)?;
                    }
                }
                next += 63 * 8;
            }
        }
        Ok(())
    }

    fn gnu_hash_len(&self, h: u64) -> Res<u64> {
        let b = &self.image;
        let (buckets, first, bloom) = (u32_at(b, h)? as u64, u32_at(b, h + 4)? as u64, u32_at(b, h + 8)? as u64);
        let at = h + 16 + bloom * 8;
        let mut last = 0;
        for i in 0..buckets {
            last = last.max(u32_at(b, at + i * 4)? as u64);
        }
        if last < first {
            return Ok(first);
        }
        while u32_at(b, at + buckets * 4 + (last - first) * 4)? & 1 == 0 {
            last += 1;
        }
        Ok(last + 1)
    }

    /// Function ranges from .eh_frame_hdr's sorted table.
    fn unwind(&mut self, h: u64) -> Res<()> {
        let b = &self.image;
        let enc = u32_at(b, h)?.to_le_bytes();
        // Version 1, count as udata4, table as sdata4 relative to the header: what every current linker writes.
        if enc[0] != 1 || enc[2] != 0x03 || enc[3] != 0x3b {
            return Ok(());
        }
        let ptr = if enc[1] & 15 == 0xc || enc[1] & 15 == 4 { 8 } else { 4 };
        let count = u32_at(b, h + 4 + ptr)? as u64;
        let mut found = vec![];
        let mut pads = BTreeSet::new();
        for i in 0..count {
            let p = h + 8 + ptr + i * 8;
            let start = h.wrapping_add(u32_at(b, p)? as i32 as u64);
            let fde = h.wrapping_add(u32_at(b, p + 4)? as i32 as u64);
            let cie = (fde + 4).wrapping_sub(u32_at(b, fde + 4)? as u64);
            let (code_enc, lsda_enc) = encodings(b, cie)?;
            let size = match code_enc & 15 {
                0x3 | 0xb => u32_at(b, fde + 12)? as u64,
                0x0 | 0x4 | 0xc => u64_at(b, fde + 16)?,
                _ => continue,
            };
            if self.is_code(start) && size >= 4 {
                found.push((start, start + size));
                if lsda_enc != 0xff {
                    let at = fde + 8 + if matches!(code_enc & 15, 3 | 11) { 8 } else { 16 };
                    // Damage here only costs exceptions in this one function.
                    if let Ok(list) = landing_pads(b, at, lsda_enc, start) {
                        pads.extend(list.into_iter().filter(|&p| self.is_code(p)));
                    }
                }
            }
        }
        self.ranges.extend(found);
        self.pads = pads;
        Ok(())
    }
}

/// Addresses in an LSDA's call-site table. `at` is the augmentation data of the function's FDE.
fn landing_pads(b: &[u8], at: u64, enc: u8, start: u64) -> Res<Vec<u64>> {
    let mut s = Sleb { b, at: at as usize };
    if s.unsigned()? == 0 {
        return Ok(vec![]);
    }
    let here = s.at as u64;
    let Some(table) = s.pointer(enc)?.filter(|&p| p != here && p != 0) else {
        return Ok(vec![]);
    };
    let mut s = Sleb { b, at: table as usize };
    let base = match s.byte()? {
        0xff => start,
        e => s.pointer(e)?.unwrap_or(start),
    };
    if s.byte()? != 0xff {
        s.unsigned()?; // where the type table ends
    }
    let enc = s.byte()?;
    let len = s.unsigned()? as usize;
    let end = s.at.checked_add(len).filter(|&e| e <= b.len()).ok_or("damaged exception table")?;
    let mut out = vec![];
    while s.at < end {
        let mut v = [0u64; 3];
        for x in &mut v {
            *x = match enc & 15 {
                1 => s.unsigned()?,
                2 | 10 => s.fixed::<2>()?,
                3 | 11 => s.fixed::<4>()?,
                _ => return Err("unusual exception table".into()),
            };
        }
        s.unsigned()?; // what to do there
        if v[2] != 0 {
            out.push(base.wrapping_add(v[2]));
        }
    }
    Ok(out)
}

/// How a CIE's functions write their code and exception table pointers (0xff: no exception table).
fn encodings(b: &[u8], cie: u64) -> Res<(u8, u8)> {
    let aug = text(b, cie + 9)?;
    if !aug.starts_with('z') {
        return Ok((0, 0xff));
    }
    let (mut code, mut lsda) = (0, 0xff);
    let mut s = Sleb {
        b,
        at: cie as usize + 10 + aug.len(),
    };
    for _ in 0..4 {
        s.next()?; // code align, data align, return register, augmentation length
    }
    for c in aug.chars().skip(1) {
        let v = *b.get(s.at).ok_or("damaged unwind data")?;
        s.at += 1;
        match c {
            'R' => code = v,
            'P' => s.at += if matches!(v & 15, 0 | 4 | 12) { 8 } else { 4 },
            'L' => lsda = v,
            _ => s.at -= 1, // S and B carry no data
        }
    }
    Ok((code, lsda))
}

/// Android's APS2 packed relocations.
fn unpack(b: &[u8], out: &mut Vec<(u64, u32, u32, i64)>) -> Res<()> {
    if b.get(..4) != Some(b"APS2") {
        return Err("unknown packed relocation format".into());
    }
    let mut s = Sleb { b, at: 4 };
    let (mut left, mut off, mut addend) = (s.next()?, s.next()?, 0i64);
    while left > 0 {
        let (size, flags) = (s.next()?, s.next()?);
        if size <= 0 || size > left {
            return Err("packed relocations are damaged".into());
        }
        let (by_info, by_delta, by_addend, has_addend) = (flags & 1 != 0, flags & 2 != 0, flags & 4 != 0, flags & 8 != 0);
        let delta = if by_delta { s.next()? } else { 0 };
        let mut info = if by_info { s.next()? } else { 0 };
        if by_addend && has_addend {
            addend += s.next()?;
        } else if !has_addend {
            addend = 0;
        }
        for _ in 0..size {
            off += if by_delta { delta } else { s.next()? };
            if !by_info {
                info = s.next()?;
            }
            if has_addend && !by_addend {
                addend += s.next()?;
            }
            out.push((off as u64, info as u32, (info >> 32) as u32, addend));
        }
        left -= size;
    }
    Ok(())
}
