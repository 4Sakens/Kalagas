//! Which registers each lifted instruction reads and writes, and what that means around calls.
//!
//! Registers live in C locals. Before a call the changed ones go back to the Cpu struct, and after it the ones that are
//! still needed are read again. Doing that for all registers at every call would be correct too, but it makes the C
//! compiler many times slower. tests/lift/check_instructions.py relies on this analysis, so a mistake shows up there.
use std::collections::BTreeMap;
use std::fmt::Write as _;

/// Bits 0-30: x registers, 31: sp, 32-63: v registers, 64-67: flags.
pub type Set = u128;
pub const SP: Set = 1 << 31;

fn number(name: &str) -> Option<u32> {
    let n = || name[1..].parse::<u32>().ok().filter(|_| name.len() < 4);
    match name {
        "sp" => Some(31),
        "fn" => Some(64),
        "fz" => Some(65),
        "fc" => Some(66),
        "fv" => Some(67),
        _ if name.starts_with('x') => n().filter(|&n| n < 31),
        _ if name.starts_with('v') => n().filter(|&n| n < 32).map(|n| n + 32),
        _ => None,
    }
}
fn members(s: Set) -> impl Iterator<Item = u32> {
    (0..68).filter(move |n| s >> n & 1 != 0)
}
fn names(n: u32) -> (String, String) {
    match n {
        31 => ("sp".into(), "c->sp".into()),
        0..=30 => (format!("x{n}"), format!("c->x[{n}]")),
        32..=63 => (format!("v{}", n - 32), format!("c->v[{}]", n - 32)),
        _ => {
            let f = ["fn", "fz", "fc", "fv"][n as usize - 64];
            (f.into(), format!("c->{f}"))
        }
    }
}
pub fn save(s: Set) -> String {
    members(s).fold(String::new(), |mut o, n| {
        let (local, home) = names(n);
        let _ = write!(o, "{home}={local};");
        o
    })
}
pub fn load(s: Set) -> String {
    members(s).fold(String::new(), |mut o, n| {
        let (local, home) = names(n);
        let _ = write!(o, "{local}={home};");
        o
    })
}
/// Declarations: registers in `fresh` start with their value, the others with `rest`.
pub fn declare(all: Set, fresh: Set, rest: &str) -> String {
    members(all).fold(String::new(), |mut o, n| {
        let (local, home) = names(n);
        let kind = match n {
            0..=31 => "uint64_t",
            32..=63 => "V",
            _ => "uint8_t",
        };
        let _ = if fresh >> n & 1 != 0 {
            write!(o, "{kind} {local}={home};")
        } else {
            write!(
                o,
                "{kind} {local}{};",
                if n < 64 && n > 31 && !rest.is_empty() { "={.d={77,77}}" } else { rest }
            )
        };
        o
    })
}

#[derive(Clone, Copy, Default, Debug)]
pub struct Effect {
    /// Every register that the text names.
    pub all: Set,
    /// May be written.
    pub writes: Set,
    /// Needed on entry.
    pub reads: Set,
}

/// Work out an instruction's effect from its C text. When in doubt, a register counts as both read and written.
pub fn effect(text: &str) -> Effect {
    let b = text.as_bytes();
    let word = |c: u8| c.is_ascii_alphanumeric() || c == b'_';
    let mut e = Effect::default();
    let (mut i, mut certain, mut quoted) = (0, true, false);
    while i < b.len() {
        if b[i] == b'"' {
            quoted = !quoted;
        }
        if quoted || !word(b[i]) {
            i += 1;
            continue;
        }
        let start = i;
        while i < b.len() && word(b[i]) {
            i += 1;
        }
        let name = &text[start..i];
        if matches!(name, "if" | "for" | "while" | "switch") {
            certain = false; // what follows may not run
        }
        let member = start > 0 && (b[start - 1] == b'.' || b[start - 1] == b'>' && start > 1 && b[start - 2] == b'-');
        let Some(n) = number(name).filter(|_| !member) else { continue };
        let bit = 1 << n;
        let first = e.all & bit == 0;
        e.all |= bit;
        // What follows the name: an assignment, to all of it or to a part?
        let mut at = i;
        while b.get(at) == Some(&b'.') || b.get(at) == Some(&b'[') {
            at += 1;
            if b[at - 1] == b'.' {
                while at < b.len() && word(b[at]) {
                    at += 1;
                }
            } else {
                let mut depth = 1;
                while at < b.len() && depth > 0 {
                    depth += (b[at] == b'[') as i32 - (b[at] == b']') as i32;
                    at += 1;
                }
            }
        }
        let rest = &b[at..];
        let assigned = rest.first() == Some(&b'=') && rest.get(1) != Some(&b'=');
        let updated = matches!(rest.first(), Some(b'+' | b'-' | b'*' | b'|' | b'&' | b'^' | b'<' | b'>')) && rest.iter().take(3).any(|&c| c == b'=') && {
            // += and the like, but not <= or >=
            let op = rest.iter().take_while(|c| b"+-*|&^<>".contains(c)).count();
            rest.get(op) == Some(&b'=') && !(op == 1 && matches!(rest[0], b'<' | b'>'))
        } || rest.starts_with(b"++")
            || rest.starts_with(b"--");
        let address = start > 0 && b[start - 1] == b'&' && (start < 2 || b[start - 2] != b'&');
        // Upper-case helpers are macros, which may write to their arguments.
        let open = text[..start].rfind(['(', ';', '{', '}']).filter(|&p| b[p] == b'(');
        let in_macro = open.is_some_and(|p| {
            let s = text[..p].rfind(|c: char| !c.is_ascii_alphanumeric() && c != '_').map_or(0, |q| q + 1);
            p - s > 1 && text[s..p].chars().all(|c| c.is_ascii_uppercase() || c.is_ascii_digit() || c == '_')
        });
        if assigned || updated || address || in_macro {
            e.writes |= bit;
        }
        let whole = assigned && at == i && {
            let end = text[at..].find(';').map_or(text.len(), |p| p + at);
            let value = &text[at..end];
            !value.match_indices(name).any(|(p, _)| {
                let v = value.as_bytes();
                !(p > 0 && word(v[p - 1])) && !v.get(p + name.len()).is_some_and(|&c| word(c))
            })
        };
        if first && !(whole && certain) {
            e.reads |= bit;
        }
    }
    e
}

pub struct Line {
    pub at: u64,
    pub text: String,
    /// Control may reach the next line.
    pub falls: bool,
}

pub struct Plan {
    pub saves: Vec<Set>,
    pub loads: Vec<Set>,
    pub entry: Set,
    pub all: Set,
    /// Save before the jump table's way out.
    pub table: Set,
    /// Needed at the start of each line.
    pub live: Vec<Set>,
}

/// Decide what to save and load at each line of a function.
pub fn plan(lines: &[Line], table: bool) -> Plan {
    let n = lines.len();
    let index: BTreeMap<u64, usize> = lines.iter().enumerate().map(|(i, l)| (l.at, i)).collect();
    let effects: Vec<Effect> = lines.iter().map(|l| effect(&l.text)).collect();
    let calls: Vec<bool> = lines.iter().map(|l| l.text.contains("LOAD")).collect();
    let saves: Vec<bool> = lines.iter().map(|l| l.text.contains("SAVE")).collect();
    let tables: Vec<bool> = lines.iter().map(|l| l.text.contains("goto table")).collect();
    let next: Vec<Vec<usize>> = lines
        .iter()
        .enumerate()
        .map(|(i, l)| {
            let mut v: Vec<usize> = l
                .text
                .match_indices("goto L")
                .filter_map(|(p, _)| {
                    let hex: String = l.text[p + 6..].chars().take_while(char::is_ascii_hexdigit).collect();
                    index.get(&u64::from_str_radix(&hex, 16).ok()?).copied()
                })
                .collect();
            if l.falls && i + 1 < n {
                v.push(i + 1);
            }
            v
        })
        .collect();

    // Forwards: registers that may differ from the Cpu struct.
    let (mut dirty, mut at_table) = (vec![0 as Set; n], 0 as Set);
    let mut again = true;
    while again {
        again = false;
        for i in 0..n {
            let out = if calls[i] { 0 } else { dirty[i] | effects[i].writes };
            for &k in &next[i] {
                if out & !dirty[k] != 0 {
                    dirty[k] |= out;
                    again |= k <= i;
                }
            }
            if tables[i] && out & !at_table != 0 {
                at_table |= out;
                for d in &mut dirty {
                    *d |= at_table;
                }
                again = true;
            }
        }
    }
    let save: Vec<Set> = (0..n).map(|i| if saves[i] { dirty[i] | effects[i].writes } else { 0 }).collect();

    // Backwards: registers whose local must hold the right value. Saving a register reads it.
    let (mut live, mut table_live) = (vec![0 as Set; n], if table { at_table } else { 0 });
    let mut load = vec![0 as Set; n];
    again = true;
    while again {
        again = false;
        for i in (0..n).rev() {
            let mut out = next[i].iter().fold(0, |s, &k| s | live[k]);
            if tables[i] {
                out |= table_live;
            }
            let e = &effects[i];
            let certain = e.writes & !e.reads; // written before any read, whatever happens
            if calls[i] {
                load[i] = out | SP;
                out = 0;
            }
            let v = e.reads | save[i] & !certain | out & !certain;
            if v & !live[i] != 0 {
                live[i] |= v;
                again = true;
            }
        }
        if table {
            let t = live.iter().fold(table_live, |s, l| s | l);
            again |= t != table_live;
            table_live = t;
        }
    }
    let all = effects.iter().fold(SP, |s, e| s | e.all) | load.iter().fold(0, |s, l| s | l);
    Plan {
        entry: live.first().copied().unwrap_or(0) | SP,
        saves: save,
        loads: load,
        all,
        table: at_table,
        live,
    }
}
