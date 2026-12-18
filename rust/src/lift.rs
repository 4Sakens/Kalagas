//! Finds functions and writes them out as C.
use crate::a64::{bits, Emit, Flow, Regs, Target};
use crate::elf::{Elf, Reloc};
use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write as _;

/// Enough to report on and to build.
pub struct Output {
    pub files: Vec<(String, Vec<u8>)>,
    pub stats: Stats,
}

#[derive(Default)]
pub struct Stats {
    pub functions: usize,
    pub instructions: usize,
    pub unknown: BTreeMap<u32, usize>,
    pub incomplete: BTreeSet<u64>,
    pub imports: Vec<String>,
    pub missing: Vec<String>,
}

struct Function {
    start: u64,
    /// Sorted instruction addresses.
    code: Vec<u64>,
}

/// If the code at `a` is a PLT stub, the import it jumps to.
fn plt(elf: &Elf, mut a: u64) -> Option<usize> {
    let mut w = elf.word(a).ok()?;
    if w == 0xd503_245f {
        a += 4; // bti c
        w = elf.word(a).ok()?;
    }
    if w & 0x9f00_001f != 0x9000_0010 {
        return None; // adrp x16
    }
    let page = ((bits(w, 23, 5) << 2 | bits(w, 30, 29)) as i32) << 11 >> 11;
    let l = elf.word(a + 4).ok()?;
    if l & 0xffc0_03ff != 0xf940_0211 {
        return None; // ldr x17, [x16, #n]
    }
    let slot = (a & !0xfff).wrapping_add(((page as i64) << 12) as u64) + ((bits(l, 21, 10) as u64) << 3);
    elf.slots.get(&slot).copied()
}

fn branch_target(w: u32, pc: u64) -> Option<(u64, bool)> {
    let rel = |v: u32, n: u32| pc.wrapping_add((((v as i64) << (64 - n)) >> (64 - n) << 2) as u64);
    if w >> 26 & 31 == 5 {
        return Some((rel(bits(w, 25, 0), 26), w >> 31 == 1));
    }
    if w >> 25 & 0x3f == 0x1a || w >> 24 == 0x54 {
        return Some((rel(bits(w, 23, 5), 19), false));
    }
    if w >> 25 & 0x3f == 0x1b {
        return Some((rel(bits(w, 18, 5), 14), false));
    }
    None
}
fn stops(w: u32) -> bool {
    // b, br, ret, brk, udf
    w >> 26 == 5 || w & 0xfe9f_0000 == 0xd61f_0000 && bits(w, 24, 21) != 1 && bits(w, 24, 21) != 9 || w & 0xffe0_001f == 0xd420_0000 || w >> 16 == 0
}

fn discover(elf: &Elf) -> Vec<Function> {
    let mut starts: BTreeSet<u64> = elf.ranges.keys().copied().collect();
    starts.extend(elf.symbols.iter().filter(|s| s.defined && s.func && elf.is_code(s.value)).map(|s| s.value));
    starts.extend(elf.init.iter().copied());
    for &p in &elf.pointers {
        // A pointer into the middle of a known function is a jump target, not a function.
        let inside = elf.ranges.range(..p).next_back().is_some_and(|(_, &end)| p < end);
        if !inside {
            starts.insert(p);
        }
    }
    let mut queue: Vec<u64> = starts.iter().copied().collect();
    let mut out = BTreeMap::new();
    while let Some(start) = queue.pop() {
        if out.contains_key(&start) {
            continue;
        }
        let code: Vec<u64> = match elf.ranges.get(&start) {
            Some(&end) => (start..end).step_by(4).filter(|&a| elf.is_code(a)).collect(),
            None => {
                // No unwind data, so follow the code itself.
                let limit = starts.range(start + 1..).next().copied().unwrap_or(u64::MAX);
                let (mut seen, mut todo) = (BTreeSet::new(), vec![start]);
                while let Some(mut a) = todo.pop() {
                    while a >= start && a < limit && elf.is_code(a) && seen.insert(a) {
                        let w = elf.word(a).unwrap_or(0);
                        if let Some((to, false)) = branch_target(w, a) {
                            if to >= start && to < limit {
                                todo.push(to);
                            }
                        }
                        if stops(w) {
                            break;
                        }
                        a += 4;
                    }
                }
                seen.into_iter().collect()
            }
        };
        let own: BTreeSet<u64> = code.iter().copied().collect();
        for &a in &code {
            if let Some((to, call)) = branch_target(elf.word(a).unwrap_or(0), a) {
                if (call || !own.contains(&to)) && elf.is_code(to) && plt(elf, to).is_none() && !out.contains_key(&to) {
                    queue.push(to);
                }
            }
        }
        out.insert(start, code);
    }
    out.into_iter()
        .filter(|(_, c)| !c.is_empty())
        .map(|(start, code)| Function { start, code })
        .collect()
}

struct Scope<'a> {
    elf: &'a Elf,
    known: &'a BTreeSet<u64>,
    own: &'a BTreeSet<u64>,
    labels: BTreeSet<u64>,
    table: bool,
}
impl Scope<'_> {
    fn go(&self, to: u64) -> String {
        if let Some(i) = plt(self.elf, to) {
            return format!("i_{i}(c);");
        }
        if self.known.contains(&to) {
            format!("f_{to:x}(c);")
        } else {
            format!("kl_trap(c,{to:#x}u,\"a branch leaves the known code\");")
        }
    }
}
impl Target for Scope<'_> {
    fn jump(&mut self, to: u64) -> String {
        if self.own.contains(&to) {
            self.labels.insert(to);
            format!("goto L{to:x};")
        } else {
            format!("SAVE {}return;", self.go(to))
        }
    }
    fn call(&mut self, to: u64) -> String {
        format!("SAVE {}LOAD", self.go(to))
    }
    fn jump_reg(&mut self, value: &str) -> String {
        self.table = true;
        format!("{{uint64_t t={value};jump=t-img;goto table;}}")
    }
    fn call_reg(&mut self, value: &str) -> String {
        format!("SAVE kl_call(c,{value});LOAD")
    }
    fn ret(&mut self) -> String {
        "SAVE return;".into()
    }
}

fn locals(r: &Regs) -> (String, String, String) {
    let (mut decl, mut save, mut load) = (String::new(), String::new(), String::new());
    for &n in &r.x {
        let _ = write!(decl, "uint64_t x{n}=c->x[{n}];");
        let _ = write!(save, "c->x[{n}]=x{n};");
        let _ = write!(load, "x{n}=c->x[{n}];");
    }
    for &n in &r.v {
        let _ = write!(decl, "V v{n}=c->v[{n}];");
        let _ = write!(save, "c->v[{n}]=v{n};");
        let _ = write!(load, "v{n}=c->v[{n}];");
    }
    if r.sp {
        decl += "uint64_t sp=c->sp;";
        save += "c->sp=sp;";
        load += "sp=c->sp;";
    }
    if r.flags {
        decl += "uint8_t fn=c->fn,fz=c->fz,fc=c->fc,fv=c->fv;";
        save += "c->fn=fn;c->fz=fz;c->fc=fc;c->fv=fv;";
        load += "fn=c->fn;fz=c->fz;fc=c->fc;fv=c->fv;";
    }
    (decl, save, load)
}

fn write_function(elf: &Elf, f: &Function, known: &BTreeSet<u64>, stats: &mut Stats, out: &mut String) {
    let own: BTreeSet<u64> = f.code.iter().copied().collect();
    let mut scope = Scope {
        elf,
        known,
        own: &own,
        labels: BTreeSet::new(),
        table: false,
    };
    let mut regs = Regs::default();
    let mut lines = vec![];
    for (i, &a) in f.code.iter().enumerate() {
        let w = elf.word(a).unwrap_or(0);
        let (mut text, flow) = match Emit::new(&mut regs, &mut scope).lift(w, a) {
            Some(x) => x,
            None if w >> 16 == 0 => (format!("kl_trap(c,{a:#x}u,\"reached data\");"), Flow::End),
            None => {
                *stats.unknown.entry(w).or_default() += 1;
                stats.incomplete.insert(f.start);
                (format!("kl_trap(c,{a:#x}u,\"instruction {w:08x} is not supported\");"), Flow::Next)
            }
        };
        stats.instructions += 1;
        let next = a + 4;
        if flow == Flow::Next && f.code.get(i + 1) != Some(&next) {
            let j = scope.jump(next);
            text += &format!(";{j}");
        }
        lines.push((a, text));
    }
    let (decl, save, load) = locals(&regs);
    if let Some(s) = elf.symbols.iter().find(|s| s.defined && s.value == f.start) {
        let _ = writeln!(out, "/* {} */", s.name.replace("*/", ""));
    }
    let _ = writeln!(
        out,
        "#define SAVE {save}\n#define LOAD {load}\nvoid f_{:x}(Cpu *c) {{\nconst uint64_t img=kl_img;(void)img;{decl}",
        f.start
    );
    if scope.table {
        out.push_str("uint64_t jump;\n");
    }
    for (a, text) in &lines {
        if scope.table || scope.labels.contains(a) {
            let _ = write!(out, "L{a:x}:");
        }
        out.push_str(text);
        out.push_str(";\n");
    }
    if scope.table {
        out.push_str("return;\ntable: switch(jump){\n");
        for (a, _) in &lines {
            let _ = write!(out, "case {a:#x}u:goto L{a:x};");
        }
        out.push_str("\ndefault:SAVE kl_call(c,img+jump);return;}\n");
    }
    out.push_str("}\n#undef SAVE\n#undef LOAD\n");
}

const BRIDGES: &str = include_str!("bridges.txt");

/// C for one import, from its line in bridges.txt.
fn bridge(name: &str, i: usize) -> Option<String> {
    let line = BRIDGES.lines().find(|l| l.split_whitespace().next() == Some(name))?;
    let sig = line.split_whitespace().nth(1)?;
    if sig == "!" {
        return Some(format!("void kh_{name}(Cpu*);void i_{i}(Cpu*c){{kh_{name}(c);}}"));
    }
    let (ret, args) = sig.split_once(':')?;
    let (mut gp, mut fp, mut list) = (0, 0, vec![]);
    for a in args.chars() {
        let (n, text) = match a {
            'f' => (&mut fp, "c->v[N].f[0]"),
            'd' => (&mut fp, "c->v[N].g[0]"),
            'i' => (&mut gp, "(int32_t)c->x[N]"),
            'u' => (&mut gp, "(uint32_t)c->x[N]"),
            'l' => (&mut gp, "(long long)c->x[N]"),
            'z' => (&mut gp, "(size_t)c->x[N]"),
            'F' => (&mut gp, "kl_file(c->x[N])"),
            _ => (&mut gp, "(void*)(uintptr_t)c->x[N]"),
        };
        list.push(if *n < 8 {
            text.replace('N', &n.to_string())
        } else {
            let at = *n - 8;
            match a {
                'i' => format!("(int32_t)k_r32(c->sp+{})", at * 8),
                'u' => format!("k_r32(c->sp+{})", at * 8),
                'p' => format!("(void*)(uintptr_t)k_r64(c->sp+{})", at * 8),
                _ => return None,
            }
        });
        *n += 1;
    }
    let call = format!("{name}({})", list.join(","));
    let body = match ret {
        "v" => format!("{call};"),
        "f" => format!("c->v[0]=k_vd(k_from32({call}));"),
        "d" => format!("c->v[0]=k_vd(k_from64({call}));"),
        "i" | "u" => format!("c->x[0]=(uint32_t)({call});"),
        "p" => format!("c->x[0]=(uintptr_t)({call});"),
        _ => format!("c->x[0]=(uint64_t)(long long)({call});"),
    };
    Some(format!("void i_{i}(Cpu*c){{{body}}}"))
}

pub fn bridged(name: &str) -> bool {
    bridge(name, 0).is_some()
}

pub fn scan(elf: &Elf) -> Stats {
    run(elf, false).stats
}

pub fn lift(elf: &Elf) -> Output {
    run(elf, true)
}

fn run(elf: &Elf, keep: bool) -> Output {
    let functions = discover(elf);
    let known: BTreeSet<u64> = functions.iter().map(|f| f.start).collect();
    let mut stats = Stats {
        functions: functions.len(),
        imports: elf.imports.clone(),
        ..Stats::default()
    };
    let mut files: Vec<(String, Vec<u8>)> = vec![];
    let head = "/* Made by kalagas-lift. Do not edit: lift again instead. */\n";
    let mut text = String::new();
    // Files stay small so that compilers do not run out of memory, and so that builds run in parallel.
    const FILE: usize = 1 << 20;
    let flush = |text: &mut String, files: &mut Vec<(String, Vec<u8>)>| {
        if keep && !text.is_empty() {
            files.push((
                format!("code_{:03}.c", files.len()),
                format!("{head}#include \"lifted.h\"\n{text}").into_bytes(),
            ));
        }
        text.clear();
    };
    for f in &functions {
        write_function(elf, f, &known, &mut stats, &mut text);
        if text.len() > FILE {
            flush(&mut text, &mut files);
        }
    }
    flush(&mut text, &mut files);

    let (mut header, mut table) = (String::from(head), String::from(head));
    header += "#pragma once\n#include \"kl.h\"\n";
    table += "#include \"lifted.h\"\n#include \"kl_bridge.h\"\n";
    for f in &functions {
        let _ = writeln!(header, "void f_{:x}(Cpu*);", f.start);
    }
    for (i, name) in elf.imports.iter().enumerate() {
        let _ = writeln!(header, "void i_{i}(Cpu*);");
        match bridge(name, i) {
            Some(b) => table += &b,
            None => {
                if !elf.optional.contains(&i) {
                    stats.missing.push(name.clone());
                }
                let _ = write!(table, "void i_{i}(Cpu*c){{static int seen;kl_missing(c,{i},&seen);}}");
            }
        }
        table.push('\n');
    }
    table += "const KlFn kl_functions[]={\n";
    for f in &functions {
        let _ = writeln!(table, "{{{:#x}u,f_{:x}}},", f.start, f.start);
    }
    let _ = writeln!(table, "}};\nconst unsigned kl_function_count={};", functions.len());
    table += "const KlImport kl_imports[]={\n";
    for (i, name) in elf.imports.iter().enumerate() {
        let _ = writeln!(table, "{{{:?},i_{i}}},", name);
    }
    let _ = writeln!(table, "{{0,0}}}};\nconst unsigned kl_import_count={};", elf.imports.len());
    table += "const KlExport kl_exports[]={\n";
    for s in elf.symbols.iter().filter(|s| s.defined && !s.name.is_empty()) {
        let _ = writeln!(table, "{{{:?},{:#x}u}},", s.name, s.value);
    }
    table += "{0,0}};\nconst uint32_t kl_init[]={";
    for a in &elf.init {
        let _ = write!(table, "{a:#x}u,");
    }
    let _ = writeln!(table, "0}};\nconst unsigned kl_init_count={};", elf.init.len());
    if keep {
        files.push(("lifted.h".into(), header.into_bytes()));
        files.push(("tables.c".into(), table.into_bytes()));
        files.push(("image.bin".into(), image(elf)));
    }
    Output { files, stats }
}

/// Marks a slot for an optional import that has no bridge: it stays null.
const NULL_IMPORT: u32 = u32::MAX;

/// Image file: "KLIMG1\0\0", memory size, stored size, relocation count, relocations, bytes. All little-endian u32.
fn image(elf: &Elf) -> Vec<u8> {
    let stored = elf.image.iter().rposition(|&b| b != 0).map_or(0, |n| n + 1);
    let mut b = b"KLIMG1\0\0".to_vec();
    let mut put = |v: u32| b.extend(v.to_le_bytes());
    put(elf.image.len() as u32);
    put(stored as u32);
    put(elf.relocs.len() as u32);
    for r in &elf.relocs {
        let (at, import, value) = match *r {
            Reloc::Relative { at, value } => (at, 0, value as u32),
            Reloc::Import { at, index, .. } if elf.optional.contains(&index) && !bridged(&elf.imports[index]) => (at, NULL_IMPORT, 0),
            Reloc::Import { at, index, addend } => (at, index as u32 + 1, addend as u32),
        };
        put(at as u32);
        put(import);
        put(value);
    }
    b.extend(&elf.image[..stored]);
    b
}

/// Lift lone instruction words into test functions. Used by the emulator comparison in tests/.
pub fn words(list: &[u32]) -> (String, Vec<u32>) {
    struct Alone;
    impl Target for Alone {
        fn jump(&mut self, _: u64) -> String {
            "return;".into()
        }
        fn call(&mut self, _: u64) -> String {
            String::new()
        }
        fn jump_reg(&mut self, _: &str) -> String {
            String::new()
        }
        fn call_reg(&mut self, _: &str) -> String {
            String::new()
        }
        fn ret(&mut self) -> String {
            String::new()
        }
    }
    let (mut out, mut unknown) = (String::from("#include \"kl.h\"\n#define img UINT64_C(0)\n"), vec![]);
    let mut names = String::new();
    for (i, &w) in list.iter().enumerate() {
        let mut regs = Regs::default();
        match Emit::new(&mut regs, &mut Alone).lift(w, 0) {
            Some((text, _)) => {
                let (decl, save, _) = locals(&regs);
                let _ = writeln!(out, "static void t{i}(Cpu *c){{/*{w:08x}*/{decl}{text};{save}}}");
                let _ = write!(names, "t{i},");
            }
            None => {
                unknown.push(w);
                names += "0,";
            }
        }
    }
    let _ = writeln!(out, "void (*const tests[])(Cpu*)={{{names}}};");
    (out, unknown)
}
