//! Finds functions and writes them out as C.
use crate::a64::{bits, Emit, Flow, Regs, Target};
use crate::elf::{Elf, Reloc};
use crate::flow::{self, Line};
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
    module: usize,
    elf: &'a Elf,
    known: &'a BTreeSet<u64>,
    own: &'a BTreeSet<u64>,
    linked: &'a Exports<'a>,
    labels: BTreeSet<u64>,
    table: bool,
    /// This function moves the stack pointer in an unusual way, so it may return somewhere new.
    odd: bool,
    pads: BTreeSet<u64>,
    /// The instruction being lifted.
    at: u64,
    /// The library stops its threads with signals, so loops without calls must look for them too.
    poll: bool,
}
/// After a call: leave if an exception or longjmp is on its way to a caller, and deliver signals.
const UP: &str = "UP ";
impl Scope<'_> {
    fn go(&self, to: u64) -> String {
        if let Some(i) = plt(self.elf, to) {
            return format!("i{}_{i}(c);", self.module);
        }
        if self.known.contains(&to) {
            format!("f{}_{to:x}(c);", self.module)
        } else {
            format!("kl_trap(c,{to:#x}u,\"a branch leaves the known code\");")
        }
    }
}
impl Target for Scope<'_> {
    fn jump(&mut self, to: u64) -> String {
        if self.own.contains(&to) {
            self.labels.insert(to);
            if self.poll && to <= self.at {
                return format!("{{if(K_RARE(c->stop)){{SAVE kl_signals(c);}}goto L{to:x};}}");
            }
            format!("goto L{to:x};")
        } else {
            format!("SAVE {}return;", self.go(to))
        }
    }
    fn call(&mut self, to: u64, back: u64) -> String {
        let mut up = UP;
        if let Some(i) = plt(self.elf, to) {
            let name = self.elf.imports[i].as_str();
            if matches!(name, "setjmp" | "_setjmp" | "sigsetjmp" | "__sigsetjmp") {
                self.pads.insert(back);
            }
            if !self.linked.contains_key(name) && sig(name).is_some_and(|s| s != "!") {
                up = ""; // a plain C function
            }
        }
        format!("SAVE {}{up}LOAD", self.go(to))
    }
    fn jump_reg(&mut self, value: &str) -> String {
        self.table = true;
        format!("{{uint64_t t={value};jump=t-img;goto table;}}")
    }
    fn call_reg(&mut self, value: &str) -> String {
        format!("SAVE kl_call(c,{value});{UP}LOAD")
    }
    fn ret(&mut self) -> String {
        if self.odd {
            return "SAVE if(x30!=lr0)kl_call(c,x30);return;".into();
        }
        "SAVE return;".into()
    }
    fn system(&mut self) -> String {
        format!("SAVE kl_svc(c);{UP}LOAD")
    }
}

#[allow(clippy::too_many_arguments)]
fn write_function(
    module: usize,
    elf: &Elf,
    linked: &Exports,
    poll: bool,
    pads: &mut BTreeSet<u64>,
    f: &Function,
    known: &BTreeSet<u64>,
    stats: &mut Stats,
    out: &mut String,
) {
    let own: BTreeSet<u64> = f.code.iter().copied().collect();
    let mut scope = Scope {
        module,
        elf,
        known,
        own: &own,
        linked,
        labels: BTreeSet::new(),
        table: false,
        // mov sp, xN, other than from the frame pointer
        odd: f
            .code
            .iter()
            .any(|&a| elf.word(a).is_ok_and(|w| w & 0xff80_001f == 0x9100_001f && !matches!(bits(w, 9, 5), 29 | 31))),
        pads: elf.pads.intersection(&own).copied().collect(),
        at: 0,
        poll,
    };
    let mut regs = Regs::default();
    let mut lines = vec![];
    for (i, &a) in f.code.iter().enumerate() {
        let w = elf.word(a).unwrap_or(0);
        scope.at = a;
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
        lines.push(Line {
            at: a,
            text,
            falls: flow == Flow::Next && f.code.get(i + 1) == Some(&next),
        });
    }
    pads.extend(&scope.pads);
    let plan = flow::plan(&lines, scope.table);
    let up = if scope.pads.is_empty() { "return" } else { "goto up" };
    if let Some(s) = elf.symbols.iter().find(|s| s.defined && s.value == f.start) {
        let _ = writeln!(out, "/* {} */", s.name.replace("*/", ""));
    }
    let _ = writeln!(
        out,
        "#define UP if(K_RARE(c->stop)&&kl_stop(c)){up};\nvoid f{module}_{:x}(Cpu *c) {{\nconst uint64_t img=kl_img[{module}];(void)img;{}",
        f.start,
        flow::declare(plan.all, plan.entry, "")
    );
    if scope.odd {
        out.push_str("const uint64_t lr0=c->x[30];\n");
    }
    if scope.table {
        out.push_str("uint64_t jump;\n");
    }
    for (i, Line { at: a, text, .. }) in lines.iter().enumerate() {
        if scope.table || scope.labels.contains(a) || scope.pads.contains(a) {
            let _ = write!(out, "L{a:x}:");
        }
        if text.contains("SAVE") {
            out.push_str(&text.replace("SAVE ", &flow::save(plan.saves[i])).replace("LOAD", &flow::load(plan.loads[i])));
        } else {
            out.push_str(text);
        }
        out.push_str(";\n");
    }
    if scope.table {
        out.push_str("return;\ntable: switch(jump){\n");
        for Line { at: a, .. } in &lines {
            let _ = write!(out, "case {a:#x}u:goto L{a:x};");
        }
        let _ = write!(out, "\ndefault:{}kl_call(c,img+jump);return;}}\n", flow::save(plan.table));
    }
    if !scope.pads.is_empty() {
        out.push_str("return;\nup: if(c->sp==sp)switch(c->go-img){\n");
        for (i, Line { at: a, .. }) in lines.iter().enumerate().filter(|(_, l)| scope.pads.contains(&l.at)) {
            let _ = write!(out, "case {a:#x}u:c->go=0;kl_settle(c);{}goto L{a:x};", flow::load(plan.live[i]));
        }
        out.push_str("\n}return;\n");
    }
    out.push_str("}\n#undef UP\n");
}

const BRIDGES: &str = include_str!("bridges.txt");

/// How an import is passed on: see scripts/make_bridges.py.
fn sig(name: &str) -> Option<&'static str> {
    static MAP: std::sync::OnceLock<BTreeMap<&str, &str>> = std::sync::OnceLock::new();
    MAP.get_or_init(|| BRIDGES.lines().filter_map(|l| l.split_once(' ')).collect())
        .get(name)
        .map(|s| s.trim_end_matches(" 3"))
}

/// Whether a function came with OpenGL ES 3.
pub fn gles3(name: &str) -> bool {
    name.starts_with("gl") && BRIDGES.lines().any(|l| l.ends_with(" 3") && l.split(' ').next() == Some(name))
}

/// C for one import, from its line in bridges.txt.
fn bridge(name: &str, i: &str) -> Option<String> {
    let sig = sig(name)?;
    if sig == "=" {
        return Some(format!("void i{i}(Cpu*c){{kl_trap(c,0,\"{name} is a variable, not a function\");}}"));
    }
    // Graphics and assets belong to the page's main thread.
    let main = if ["gl", "egl", "AAsset"].iter().any(|p| name.starts_with(p)) {
        format!("KL_MAIN(i{i})")
    } else {
        String::new()
    };
    if sig == "!" {
        return Some(format!("void kh_{name}(Cpu*);void i{i}(Cpu*c){{{main}kh_{name}(c);}}"));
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
    Some(format!("void i{i}(Cpu*c){{{main}{body}}}"))
}

pub fn bridged(name: &str) -> bool {
    bridge(name, "").is_some()
}

pub fn scan(elf: Elf) -> Stats {
    run(&[(String::new(), elf)], false).stats
}

/// Lift libraries that belong together. Earlier ones are loaded, and initialised, first.
pub fn lift(modules: &[(String, Elf)]) -> Output {
    run(modules, true)
}

/// Who provides each name that the libraries export, as (library, address).
type Exports<'a> = BTreeMap<&'a str, (usize, u64)>;

fn run(modules: &[(String, Elf)], keep: bool) -> Output {
    let mut exports = Exports::new();
    for (m, (_, elf)) in modules.iter().enumerate() {
        for s in elf.symbols.iter().filter(|s| s.defined && !s.name.is_empty()) {
            exports.entry(&s.name).or_insert((m, s.value));
        }
    }
    let poll = modules
        .iter()
        .any(|(_, e)| e.imports.iter().any(|n| matches!(n.as_str(), "pthread_kill" | "tgkill" | "sigsuspend")));
    let head = "/* Made by kalagas-lift. Do not edit: lift again instead. */\n";
    let mut stats = Stats::default();
    let mut files: Vec<(String, Vec<u8>)> = vec![];
    let mut header = format!("{head}#pragma once\n#include \"kl.h\"\n");
    let mut table = format!("{head}#include \"lifted.h\"\n#include \"kl_bridge.h\"\n");
    let mut list = String::from("const KlModule kl_modules[]={\n");
    for (m, (name, elf)) in modules.iter().enumerate() {
        module(m, elf, &exports, poll, keep, head, &mut stats, &mut files, &mut header, &mut table);
        let _ = writeln!(list, "{{{name:?},functions{m},sizeof functions{m}/sizeof*functions{m},imports{m},{},exports{m},init{m},{},pads{m},sizeof pads{m}/sizeof*pads{m}-1,{:#x}u,{:#x}u,{:#x}u}},", elf.imports.len(), elf.init.len(), elf.tls.0, elf.tls.1, elf.tls.2);
        if keep {
            files.push((format!("image_{m}.bin"), image(elf, &exports)));
        }
    }
    let _ = write!(table, "{list}}};\nconst unsigned kl_module_count={0};\nuint64_t kl_img[{0}];\n", modules.len());
    // Libraries that look functions up by name may ask for any of them.
    if modules.iter().any(|(_, e)| e.imports.iter().any(|n| n == "dlsym" || n == "eglGetProcAddress")) {
        let part = |l: &str, n: &str| match () {
            _ if l.ends_with(" 3") => 2,
            _ if n != "__android_log_print" && ["gl", "egl", "AAsset", "__android_log"].iter().any(|p| n.starts_with(p)) => 1,
            _ => 0,
        };
        let mut bodies = [String::new(), String::new(), String::new()];
        let mut rows = bodies.clone();
        for l in BRIDGES.lines() {
            let Some((n, _)) = l.split_once(' ').filter(|s| s.1 != "=") else { continue };
            bodies[part(l, n)].push_str(&bridge(n, &format!("_{n}")).unwrap_or_default());
            bodies[part(l, n)].push('\n');
            let _ = write!(rows[part(l, n)], "{{{n:?},i_{n}}},");
        }
        let guard = |s: &[String; 3]| format!("{}\n#ifdef KALAGAS_WEB\n{}\n#ifdef KALAGAS_GLES3\n{}\n#endif\n#endif\n", s[0], s[1], s[2]);
        let _ = write!(table, "{}const KlImport kl_names[]={{\n{}{{0,0}}}};\n", guard(&bodies), guard(&rows));
    } else {
        table.push_str("const KlImport kl_names[]={{0,0}};\n");
    }
    if keep {
        files.push(("lifted.h".into(), header.into_bytes()));
        files.push(("tables.c".into(), table.into_bytes()));
    }
    stats.missing.sort();
    stats.missing.dedup();
    Output { files, stats }
}

#[allow(clippy::too_many_arguments)]
fn module(
    m: usize,
    elf: &Elf,
    exports: &Exports,
    poll: bool,
    keep: bool,
    head: &str,
    stats: &mut Stats,
    files: &mut Vec<(String, Vec<u8>)>,
    header: &mut String,
    table: &mut String,
) {
    let functions = discover(elf);
    let known: BTreeSet<u64> = functions.iter().map(|f| f.start).collect();
    stats.functions += functions.len();
    stats.imports.extend(elf.imports.iter().filter(|n| !exports.contains_key(n.as_str())).cloned());
    let mut text = String::new();
    // Files stay small so that compilers do not run out of memory, and so that builds run in parallel.
    const FILE: usize = 1 << 20;
    let flush = |text: &mut String, files: &mut Vec<(String, Vec<u8>)>| {
        if keep && !text.is_empty() {
            files.push((
                format!("code_{m}_{:03}.c", files.len()),
                format!("{head}#include \"lifted.h\"\n{text}").into_bytes(),
            ));
        }
        text.clear();
    };
    let mut pads = BTreeSet::new();
    for f in &functions {
        write_function(m, elf, exports, poll, &mut pads, f, &known, stats, &mut text);
        if text.len() > FILE {
            flush(&mut text, files);
        }
    }
    flush(&mut text, files);

    for f in &functions {
        let _ = writeln!(header, "void f{m}_{:x}(Cpu*);", f.start);
    }
    for (i, name) in elf.imports.iter().enumerate() {
        let _ = writeln!(header, "void i{m}_{i}(Cpu*);");
        if let Some(&(k, at)) = exports.get(name.as_str()) {
            // Another lifted library has it. Going through the address also covers variables and late finds.
            let _ = writeln!(table, "void i{m}_{i}(Cpu*c){{kl_call(c,kl_img[{k}]+{at:#x}u);}}");
        } else if let Some(b) = bridge(name, &format!("{m}_{i}")) {
            table.push_str(&b);
            table.push('\n');
        } else {
            if !elf.optional.contains(&i) {
                stats.missing.push(name.clone());
            }
            let _ = writeln!(table, "void i{m}_{i}(Cpu*c){{static int seen;kl_missing(c,{name:?},&seen);}}");
        }
    }
    let _ = writeln!(table, "static const KlFn functions{m}[]={{");
    for f in &functions {
        let _ = writeln!(table, "{{{:#x}u,f{m}_{:x}}},", f.start, f.start);
    }
    let _ = writeln!(table, "}};\nstatic const KlImport imports{m}[]={{");
    for (i, name) in elf.imports.iter().enumerate() {
        let _ = writeln!(table, "{{{name:?},i{m}_{i}}},");
    }
    let _ = writeln!(table, "{{0,0}}}};\nstatic const KlExport exports{m}[]={{");
    for s in elf.symbols.iter().filter(|s| s.defined && !s.name.is_empty()) {
        let _ = writeln!(table, "{{{:?},{:#x}u}},", s.name, s.value);
    }
    let _ = write!(table, "{{0,0}}}};\nstatic const uint32_t init{m}[]={{");
    for a in &elf.init {
        let _ = write!(table, "{a:#x}u,");
    }
    let _ = write!(table, "0}};\nstatic const uint32_t pads{m}[]={{");
    for a in &pads {
        let _ = write!(table, "{a:#x}u,");
    }
    table.push_str("0};\n");
}

/// Marks a slot for an optional import that has no bridge: it stays null.
const NULL_IMPORT: u32 = u32::MAX;
/// Marks a slot that points into another lifted library; the low bits say which.
const OTHER_LIBRARY: u32 = 1 << 31;
/// Marks a thread-local variable's descriptor.
const THREAD_LOCAL: u32 = 1 << 30;

/// Image file: "KLIMG2\0\0", memory size, stored size, relocation count, relocations, bytes. All little-endian u32.
fn image(elf: &Elf, exports: &Exports) -> Vec<u8> {
    let stored = elf.image.iter().rposition(|&b| b != 0).map_or(0, |n| n + 1);
    let mut b = b"KLIMG2\0\0".to_vec();
    let mut put = |v: u32| b.extend(v.to_le_bytes());
    put(elf.image.len() as u32);
    put(stored as u32);
    put(elf.relocs.len() as u32);
    for r in &elf.relocs {
        let (at, kind, value) = match *r {
            Reloc::Tls { at, offset } => (at, THREAD_LOCAL, offset as u32),
            Reloc::Relative { at, value } => (at, 0, value as u32),
            Reloc::Import { at, index, addend } => match exports.get(elf.imports[index].as_str()) {
                Some(&(m, v)) => (at, OTHER_LIBRARY | m as u32, v.wrapping_add(addend as u64) as u32),
                None if elf.optional.contains(&index) && !bridged(&elf.imports[index]) => (at, NULL_IMPORT, 0),
                None => (at, index as u32 + 1, addend as u32),
            },
        };
        put(at as u32);
        put(kind);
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
        fn call(&mut self, _: u64, _: u64) -> String {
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
        fn system(&mut self) -> String {
            String::new()
        }
    }
    let (mut out, mut unknown) = (String::from("#include \"kl.h\"\n#define img UINT64_C(0)\n"), vec![]);
    let mut names = String::new();
    for (i, &w) in list.iter().enumerate() {
        let mut regs = Regs::default();
        match Emit::new(&mut regs, &mut Alone).lift(w, 0) {
            Some((text, _)) => {
                // Registers the analysis calls "not read" start as rubbish, and only those it calls "written" are kept.
                let e = flow::effect(&text);
                let (decl, save) = (flow::declare(e.all, e.reads, "=77"), flow::save(e.writes));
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
