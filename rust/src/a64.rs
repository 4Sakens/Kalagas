//! One A64 instruction in, C statements out. Names such as x0, v3, sp, fn (flag N) are locals of the
//! generated function; helpers starting with k_ live in kl.h. An unknown encoding returns None.
use std::collections::BTreeSet;

#[derive(Clone, Copy, PartialEq, Debug)]
pub enum Flow {
    Next,
    /// Never falls through.
    End,
}

/// What a lifted instruction needs from the function around it.
pub trait Target {
    /// Statement that jumps to an address inside or outside the current function.
    fn jump(&mut self, to: u64) -> String;
    /// Statement that calls the function at an address and comes back.
    fn call(&mut self, to: u64, back: u64) -> String;
    /// Statements for `br`: a jump table or a tail call.
    fn jump_reg(&mut self, value: &str) -> String;
    fn call_reg(&mut self, value: &str) -> String;
    fn ret(&mut self) -> String;
    /// Statements for `svc`: ask the kernel.
    fn system(&mut self) -> String;
}

#[derive(Default)]
pub struct Regs {
    pub x: BTreeSet<u32>,
    pub v: BTreeSet<u32>,
    pub sp: bool,
    pub flags: bool,
}

pub struct Emit<'a> {
    pub regs: &'a mut Regs,
    pub target: &'a mut dyn Target,
    out: String,
    w: u32,
}

const U: [&str; 4] = ["b", "h", "s", "d"];
const I: [&str; 4] = ["sb", "sh", "ss", "sd"];
const UT: [&str; 4] = ["uint8_t", "uint16_t", "uint32_t", "uint64_t"];
const IT: [&str; 4] = ["int8_t", "int16_t", "int32_t", "int64_t"];
const COND: [&str; 8] = ["fz", "fc", "fn", "fv", "(fc&&!fz)", "fn==fv", "(fn==fv&&!fz)", "1"];

pub fn bits(w: u32, hi: u32, lo: u32) -> u32 {
    w >> lo & ((1u64 << (hi - lo + 1)) - 1) as u32
}
fn sext(v: u32, n: u32) -> i64 {
    ((v as i64) << (64 - n)) >> (64 - n)
}
fn cond(c: u32) -> String {
    let t = COND[(c >> 1) as usize];
    if c & 1 == 1 && c != 15 {
        format!("(!({t}))")
    } else {
        t.into()
    }
}

/// The bitmask immediate of logical instructions and bitfield moves: (wmask, tmask).
pub fn bit_masks(n: u32, imms: u32, immr: u32, immediate: bool) -> Option<(u64, u64)> {
    let combined = n << 6 | (!imms & 0x3f);
    if combined < 2 {
        return None;
    }
    let len = 31 - combined.leading_zeros();
    let levels = (1 << len) - 1;
    if immediate && imms & levels == levels {
        return None;
    }
    let (s, r, size) = (imms & levels, immr & levels, 1u32 << len);
    let ones = |n: u32| if n >= 64 { u64::MAX } else { (1u64 << n) - 1 };
    let rep = |e: u64| (0..64 / size).fold(0u64, |a, i| a | e << (i * size));
    let welem = ones(s + 1);
    let rot = if r == 0 { welem } else { (welem >> r | welem << (size - r)) & ones(size) };
    Some((rep(rot), rep(ones((s.wrapping_sub(r) & levels) + 1))))
}

macro_rules! o { ($s:expr, $($a:tt)*) => { $s.out.push_str(&format!($($a)*)) } }

impl<'a> Emit<'a> {
    pub fn new(regs: &'a mut Regs, target: &'a mut dyn Target) -> Self {
        Emit {
            regs,
            target,
            out: String::new(),
            w: 0,
        }
    }

    fn f(&self, hi: u32, lo: u32) -> u32 {
        bits(self.w, hi, lo)
    }
    fn bit(&self, n: u32) -> bool {
        self.w >> n & 1 == 1
    }
    fn rd(&self) -> u32 {
        self.f(4, 0)
    }
    fn rn(&self) -> u32 {
        self.f(9, 5)
    }
    fn rm(&self) -> u32 {
        self.f(20, 16)
    }

    /// Register value; 31 is zero.
    fn x(&mut self, n: u32) -> String {
        if n == 31 {
            return "UINT64_C(0)".into();
        }
        self.regs.x.insert(n);
        format!("x{n}")
    }
    fn r(&mut self, n: u32, sf: bool) -> String {
        let x = self.x(n);
        if sf {
            x
        } else {
            format!("(uint32_t){x}")
        }
    }
    fn s(&mut self, n: u32, sf: bool) -> String {
        let x = self.x(n);
        format!("(int{}_t){x}", if sf { 64 } else { 32 })
    }
    /// Register value; 31 is the stack pointer.
    fn xsp(&mut self, n: u32) -> String {
        if n == 31 {
            self.regs.sp = true;
            "sp".into()
        } else {
            self.x(n)
        }
    }
    fn set(&mut self, n: u32, sf: bool, e: &str) {
        if n == 31 {
            o!(self, "(void)({e});");
        } else {
            self.regs.x.insert(n);
            if sf {
                o!(self, "x{n}={e};");
            } else {
                o!(self, "x{n}=(uint32_t)({e});");
            }
        }
    }
    fn set_sp(&mut self, n: u32, sf: bool, e: &str) {
        if n == 31 {
            self.regs.sp = true;
            o!(self, "sp={}({e});", if sf { "" } else { "(uint32_t)" });
        } else {
            self.set(n, sf, e);
        }
    }
    fn v(&mut self, n: u32) -> String {
        self.regs.v.insert(n);
        format!("v{n}")
    }
    fn flags(&mut self) {
        self.regs.flags = true;
    }
    /// Store a scalar of 1 << size bytes and clear the rest of the register.
    fn set_v(&mut self, n: u32, size: u32, e: &str) {
        let v = self.v(n);
        match size {
            4 => o!(self, "{v}={e};"),
            3 => o!(self, "{v}=k_vd({e});"),
            _ => o!(self, "{v}=k_vd(({})({e}));", UT[size as usize]),
        }
    }

    pub fn lift(mut self, w: u32, pc: u64) -> Option<(String, Flow)> {
        self.w = w;
        let flow = match self.f(28, 25) {
            0b1000 | 0b1001 => self.data_imm(pc),
            0b1010 | 0b1011 => self.branch(pc),
            0b0100 | 0b0110 | 0b1100 | 0b1110 => self.load_store(pc),
            0b0101 | 0b1101 => self.data_reg(),
            0b0111 | 0b1111 => self.simd(),
            _ => None,
        }?;
        Some((self.out, flow))
    }

    // ---- integer, immediate ----
    fn data_imm(&mut self, pc: u64) -> Option<Flow> {
        let (sf, d, n) = (self.bit(31), self.rd(), self.rn());
        let width = if sf { 64 } else { 32 };
        match self.f(25, 23) {
            0 | 1 => {
                let imm = sext(self.f(23, 5) << 2 | self.f(30, 29), 21);
                let a = if sf {
                    (pc & !0xfff).wrapping_add((imm << 12) as u64)
                } else {
                    pc.wrapping_add(imm as u64)
                };
                self.set(d, true, &format!("img+{a:#x}u"));
            }
            2 => {
                let imm = (self.f(21, 10) as u64) << if self.bit(22) { 12 } else { 0 };
                let a = self.xsp(n);
                self.add_sub(sf, self.bit(30), self.bit(29), d, &a, &format!("UINT64_C({imm})"), true);
            }
            4 => {
                if !sf && self.bit(22) {
                    return None;
                }
                let (mask, _) = bit_masks(self.f(22, 22), self.f(15, 10), self.f(21, 16), true)?;
                let mask = if sf { mask } else { mask & 0xffff_ffff };
                let a = self.x(n);
                let opc = self.f(30, 29);
                let e = format!("({a}{}UINT64_C({mask:#x}))", ["&", "|", "^", "&"][opc as usize]);
                if opc == 3 {
                    self.logic_flags(sf, d, &e);
                } else {
                    self.set_sp(d, sf, &e);
                }
            }
            5 => {
                let (imm, shift) = (self.f(20, 5) as u64, self.f(22, 21) * 16);
                if shift >= width {
                    return None;
                }
                match self.f(30, 29) {
                    0 => self.set(d, sf, &format!("UINT64_C({:#x})", !(imm << shift))),
                    2 => self.set(d, sf, &format!("UINT64_C({:#x})", imm << shift)),
                    3 => {
                        let a = self.x(d);
                        self.set(d, sf, &format!("({a}&UINT64_C({:#x}))|UINT64_C({:#x})", !(0xffffu64 << shift), imm << shift))
                    }
                    _ => return None,
                }
            }
            6 => {
                let (immr, imms, opc) = (self.f(21, 16), self.f(15, 10), self.f(30, 29));
                if self.bit(22) != sf || immr >= width || imms >= width {
                    return None;
                }
                let a = self.r(n, sf);
                // Plain shifts and extracts read better, and compile faster, than the general form.
                if opc != 1 && imms >= immr {
                    let up = 63 - imms;
                    let cast = if opc == 0 { "(int64_t)" } else { "" };
                    self.set(d, sf, &format!("({cast}((uint64_t){a}<<{up}))>>{}", up + immr));
                    return Some(Flow::Next);
                }
                let (wmask, tmask) = bit_masks(sf as u32, imms, immr, false)?;
                let ror = format!("k_ror{width}({a},{immr})");
                let wmask = if sf { wmask } else { wmask & 0xffff_ffff };
                match opc {
                    0 => self.set(
                        d,
                        sf,
                        &format!(
                            "((uint64_t)-(int64_t)(({a}>>{imms})&1)&UINT64_C({:#x}))|({ror}&UINT64_C({:#x}))",
                            !tmask,
                            wmask & tmask
                        ),
                    ),
                    1 => {
                        let old = self.x(d);
                        self.set(
                            d,
                            sf,
                            &format!("({old}&UINT64_C({:#x}))|({ror}&UINT64_C({:#x}))", !(wmask & tmask), wmask & tmask),
                        )
                    }
                    2 => self.set(d, sf, &format!("{ror}&UINT64_C({:#x})", wmask & tmask)),
                    _ => return None,
                }
            }
            7 => {
                let lsb = self.f(15, 10);
                if self.f(30, 29) != 0 || self.bit(22) != sf || self.bit(21) || lsb >= width {
                    return None;
                }
                let (a, b) = (self.r(n, sf), self.rm());
                let b = self.r(b, sf);
                let e = if lsb == 0 { b } else { format!("({a}<<{})|({b}>>{lsb})", width - lsb) };
                self.set(d, sf, &e);
            }
            _ => return None,
        }
        Some(Flow::Next)
    }

    #[allow(clippy::too_many_arguments)]
    fn add_sub(&mut self, sf: bool, sub: bool, flags: bool, d: u32, a: &str, b: &str, to_sp: bool) {
        if flags {
            self.flags();
            let name = if sub { "sub" } else { "add" };
            let e = format!("k_{name}s{}({a},{b},&fn,&fz,&fc,&fv)", if sf { 64 } else { 32 });
            self.set(d, sf, &e);
        } else {
            let e = format!("{a}{}{b}", if sub { "-" } else { "+" });
            if to_sp {
                self.set_sp(d, sf, &e);
            } else {
                self.set(d, sf, &e);
            }
        }
    }
    fn logic_flags(&mut self, sf: bool, d: u32, e: &str) {
        self.flags();
        o!(
            self,
            "{{uint64_t t={}({e});fn=(uint8_t)(t>>{});fz=t==0;fc=fv=0;",
            if sf { "" } else { "(uint32_t)" },
            if sf { 63 } else { 31 }
        );
        self.set(d, sf, "t");
        o!(self, "}}");
    }

    // ---- branches and system ----
    fn branch(&mut self, pc: u64) -> Option<Flow> {
        let w = self.w;
        let rel = |v: u32, n: u32| pc.wrapping_add((sext(v, n) << 2) as u64);
        if w >> 26 & 31 == 5 {
            let to = rel(self.f(25, 0), 26);
            if self.bit(31) {
                self.regs.x.insert(30);
                o!(self, "x30=img+{:#x}u;", pc + 4);
                let c = self.target.call(to, pc + 4);
                self.out += &c;
                return Some(Flow::Next);
            }
            let j = self.target.jump(to);
            self.out += &j;
            return Some(Flow::End);
        }
        if w >> 25 & 0x3f == 0x1a {
            let r = self.r(self.rd(), self.bit(31));
            let j = self.target.jump(rel(self.f(23, 5), 19));
            o!(self, "if({r}{}0){{{j}}}", if self.bit(24) { "!=" } else { "==" });
            return Some(Flow::Next);
        }
        if w >> 25 & 0x3f == 0x1b {
            let bit = self.f(31, 31) << 5 | self.f(23, 19);
            let r = self.x(self.rd());
            let j = self.target.jump(rel(self.f(18, 5), 14));
            o!(self, "if({}(({r}>>{bit})&1)){{{j}}}", if self.bit(24) { "" } else { "!" });
            return Some(Flow::Next);
        }
        if w >> 24 == 0x54 && !self.bit(4) {
            self.flags();
            let j = self.target.jump(rel(self.f(23, 5), 19));
            o!(self, "if({}){{{j}}}", cond(self.f(3, 0)));
            return Some(Flow::Next);
        }
        // br, blr, ret, with or without pointer authentication (which is a no-op here)
        if w >> 25 == 0x6b && self.f(20, 16) == 31 && matches!(self.f(15, 10), 0 | 2 | 3) {
            let auth = self.f(15, 10) != 0;
            let n = self.rn();
            match (self.f(24, 21), auth) {
                (0, _) | (8, true) => {
                    let r = self.x(n);
                    let j = self.target.jump_reg(&r);
                    self.out += &j;
                    return Some(Flow::End);
                }
                (1, _) | (9, true) => {
                    let r = self.x(n);
                    self.regs.x.insert(30);
                    o!(self, "{{uint64_t t={r};x30=img+{:#x}u;", pc + 4);
                    let c = self.target.call_reg("t");
                    self.out += &c;
                    self.out.push('}');
                    return Some(Flow::Next);
                }
                (2, _) if n != 30 => {
                    let r = self.x(n);
                    let j = self.target.jump_reg(&r);
                    self.out += &j;
                    return Some(Flow::End);
                }
                (2, _) => {
                    self.regs.x.insert(30);
                    let r = self.target.ret();
                    self.out += &r;
                    return Some(Flow::End);
                }
                _ => return None,
            }
        }
        if w & 0xffff_f01f == 0xd503_201f {
            return Some(Flow::Next); // hints
        }
        if w & 0xffff_f01f == 0xd503_301f {
            if matches!(self.f(7, 5), 4 | 5) {
                o!(self, "k_fence();"); // dsb, dmb
            }
            return Some(Flow::Next);
        }
        if w & 0xffff_ffe0 == 0xd53b_d040 {
            self.set(self.rd(), true, "c->tls");
            return Some(Flow::Next);
        }
        if w & 0xffff_ffc0 == 0xd53b_4400 {
            self.set(self.rd(), true, "0"); // fpcr and fpsr read as default
            return Some(Flow::Next);
        }
        if w & 0xffff_ffc0 == 0xd51b_4400 {
            return Some(Flow::Next);
        }
        if w & 0xffff_ffe0 == 0xd53b_e040 || w & 0xffff_ffe0 == 0xd53b_e020 {
            self.set(self.rd(), true, "k_counter()"); // cntvct_el0, cntpct_el0
            return Some(Flow::Next);
        }
        if w & 0xffff_ffe0 == 0xd53b_e000 {
            self.set(self.rd(), true, "1000000000u"); // cntfrq_el0
            return Some(Flow::Next);
        }
        if w == 0xd400_0001 {
            let s = self.target.system();
            self.out += &s;
            return Some(Flow::Next);
        }
        if w & 0xffe0_001f == 0xd420_0000 {
            o!(self, "k_trap(c,{pc:#x}u,\"the program stopped itself (brk)\");");
            return Some(Flow::End);
        }
        None
    }

    // ---- integer, register ----
    fn shifted(&mut self, m: u32, sf: bool, kind: u32, n: u32) -> String {
        if n == 0 {
            return self.r(m, sf);
        }
        let w = if sf { 64 } else { 32 };
        match kind {
            0 => format!("({}<<{n})", self.r(m, sf)),
            1 => format!("({}>>{n})", self.r(m, sf)),
            2 => format!("(uint{w}_t)({}>>{n})", self.s(m, sf)),
            _ => format!("k_ror{w}({},{n})", self.r(m, sf)),
        }
    }
    fn extended(&mut self, m: u32, option: u32, shift: u32) -> String {
        let x = self.x(m);
        let t = if option & 4 != 0 { IT } else { UT }[(option & 3) as usize];
        format!("((uint64_t)({t}){x}<<{shift})")
    }

    fn data_reg(&mut self) -> Option<Flow> {
        let (sf, d, n, m) = (self.bit(31), self.rd(), self.rn(), self.rm());
        let w = if sf { 64 } else { 32 };
        match (self.bit(28), self.f(24, 21)) {
            (false, 0..=7) => {
                let amount = self.f(15, 10);
                if amount >= w {
                    return None;
                }
                let a = self.r(n, sf);
                let b = self.shifted(m, sf, self.f(23, 22), amount);
                let op = ["&", "|", "^", "&"][self.f(30, 29) as usize];
                let e = format!("({a}{op}{}{b})", if self.bit(21) { "~" } else { "" });
                if self.f(30, 29) == 3 {
                    self.logic_flags(sf, d, &e);
                } else {
                    self.set(d, sf, &e);
                }
            }
            (false, op) if op & 1 == 0 => {
                let amount = self.f(15, 10);
                if amount >= w || self.f(23, 22) == 3 {
                    return None;
                }
                let a = self.r(n, sf);
                let b = self.shifted(m, sf, self.f(23, 22), amount);
                self.add_sub(sf, self.bit(30), self.bit(29), d, &a, &b, false);
            }
            (false, 9) => {
                if self.f(12, 10) > 4 {
                    return None;
                }
                let a = self.xsp(n);
                let b = self.extended(m, self.f(15, 13), self.f(12, 10));
                self.add_sub(sf, self.bit(30), self.bit(29), d, &a, &b, true);
            }
            (true, 0) if self.f(15, 10) == 0 => {
                self.flags();
                let a = self.r(n, sf);
                let b = self.r(m, sf);
                let b = if self.bit(30) { format!("~{b}") } else { b };
                if self.bit(29) {
                    self.set(d, sf, &format!("k_adcs{w}({a},{b},fc,&fn,&fz,&fc,&fv)"));
                } else {
                    self.set(d, sf, &format!("{a}+{b}+fc"));
                }
            }
            (true, 2) if self.bit(29) && !self.bit(10) && !self.bit(4) => {
                self.flags();
                let a = self.r(n, sf);
                let b = if self.bit(11) { format!("{m}u") } else { self.r(m, sf) };
                let name = if self.bit(30) { "sub" } else { "add" };
                let nzcv = self.f(3, 0);
                o!(
                    self,
                    "if({})k_{name}s{w}({a},{b},&fn,&fz,&fc,&fv);else k_nzcv({nzcv},&fn,&fz,&fc,&fv);",
                    cond(self.f(15, 12))
                );
            }
            (true, 4) if !self.bit(29) && !self.bit(11) => {
                self.flags();
                let a = self.r(n, sf);
                let b = self.r(m, sf);
                let b = match (self.bit(30), self.bit(10)) {
                    (false, false) => b,
                    (false, true) => format!("({b}+1)"),
                    (true, false) => format!("~{b}"),
                    (true, true) => format!("(0-{b})"),
                };
                self.set(d, sf, &format!("{}?{a}:{b}", cond(self.f(15, 12))));
            }
            (true, 6) if !self.bit(29) && !self.bit(30) => {
                let a = self.r(n, sf);
                let b = self.r(m, sf);
                let op = self.f(15, 10);
                let e = match op {
                    2 => format!("k_udiv({a},{b})"),
                    3 => {
                        let (a, b) = (self.s(n, sf), self.s(m, sf));
                        format!("k_sdiv{w}({a},{b})")
                    }
                    8 => format!("{a}<<({b}&{})", w - 1),
                    9 => format!("{a}>>({b}&{})", w - 1),
                    10 => format!("{}>>({b}&{})", self.s(n, sf), w - 1),
                    11 => format!("k_ror{w}({a},{b}&{})", w - 1),
                    16..=23 if (op & 3 == 3) == sf => {
                        let poly = if op & 4 == 0 { "0xEDB88320u" } else { "0x82F63B78u" };
                        let data = self.x(m);
                        format!("k_crc32((uint32_t){a},{data},{},{poly})", 1 << (op & 3))
                    }
                    _ => return None,
                };
                let sf = sf && op < 16;
                self.set(d, sf, &e);
            }
            (true, 6) if !self.bit(29) && m == 0 => {
                let a = self.r(n, sf);
                let e = match (self.f(15, 10), sf) {
                    (0, _) => format!("k_rbit{w}({a})"),
                    (1, _) => format!("k_rev16({a})&{}", if sf { "UINT64_MAX" } else { "UINT32_MAX" }),
                    (2, true) => format!("k_rev32({a})"),
                    (2, false) => format!("__builtin_bswap32({a})"),
                    (3, true) => format!("__builtin_bswap64({a})"),
                    (4, _) => format!("k_clz{w}({a})"),
                    (5, _) => format!("k_cls{w}({a})"),
                    _ => return None,
                };
                self.set(d, sf, &e);
            }
            (true, op @ 8..=15) if self.f(30, 29) == 0 => {
                let ra = self.f(14, 10);
                let sign = if self.bit(15) { "-" } else { "+" };
                let acc = if ra == 31 && sign == "+" {
                    String::new()
                } else {
                    format!("{}{sign}", self.x(ra))
                };
                let e = match op {
                    8 => {
                        let (a, b) = (self.r(n, sf), self.r(m, sf));
                        format!("{acc}{a}*{b}")
                    }
                    9 if sf => format!("{acc}(uint64_t)((int64_t){}*{})", self.s(n, false), self.s(m, false)),
                    13 if sf => format!("{acc}(uint64_t){}*{}", self.r(n, false), self.r(m, false)),
                    10 if sf && !self.bit(15) => format!("k_smulh({},{})", self.x(n), self.x(m)),
                    14 if sf && !self.bit(15) => format!("k_umulh({},{})", self.x(n), self.x(m)),
                    _ => return None,
                };
                self.set(d, sf, &e);
            }
            _ => return None,
        }
        Some(Flow::Next)
    }

    // ---- loads and stores ----
    /// opc and size of a single-register access. Returns false if the encoding is not an access we know.
    fn access(&mut self, simd: bool, size: u32, opc: u32, t: u32, a: &str) -> Option<()> {
        if simd {
            let size = size | (opc >> 1) << 2;
            if size > 4 {
                return None;
            }
            self.simd_access(opc & 1 == 1, size, t, a);
            return Some(());
        }
        let n = 8 << size;
        match (opc, size) {
            (0, _) => {
                let v = self.x(t);
                o!(self, "k_w{n}({a},{v});");
            }
            (1, _) => self.set(t, true, &format!("k_r{n}({a})")),
            (2, 3) => {} // prfm
            (2, _) => self.set(t, true, &format!("(uint64_t)(int{n}_t)k_r{n}({a})")),
            (3, 0 | 1) => self.set(t, false, &format!("(int{n}_t)k_r{n}({a})")),
            _ => return None,
        }
        Some(())
    }
    fn simd_access(&mut self, load: bool, size: u32, t: u32, a: &str) {
        if load {
            let e = if size == 4 { format!("k_rv({a})") } else { format!("k_r{}({a})", 8 << size) };
            self.set_v(t, size, &e);
        } else {
            let v = self.v(t);
            if size == 4 {
                o!(self, "k_wv({a},{v});");
            } else {
                o!(self, "k_w{}({a},{v}.{}[0]);", 8 << size, U[size as usize]);
            }
        }
    }

    fn load_store(&mut self, pc: u64) -> Option<Flow> {
        let (t, n, simd) = (self.rd(), self.rn(), self.bit(26));
        let size = self.f(31, 30);
        match self.f(29, 27) {
            1 if !simd => return self.exclusive(),
            1 => return self.structures(),
            3 if !self.bit(24) => {
                let a = format!("img+{:#x}u", pc.wrapping_add((sext(self.f(23, 5), 19) << 2) as u64));
                match (simd, size) {
                    (false, 0) => self.set(t, true, &format!("k_r32({a})")),
                    (false, 1) => self.set(t, true, &format!("k_r64({a})")),
                    (false, 2) => self.set(t, true, &format!("(uint64_t)(int32_t)k_r32({a})")),
                    (false, _) => {}
                    (true, 0..=2) => self.simd_access(true, size + 2, t, &a),
                    _ => return None,
                }
            }
            5 => {
                let (t2, mode, load) = (self.f(14, 10), self.f(24, 23), self.bit(22));
                let scale = match (simd, size) {
                    (true, 0..=2) => size + 2,
                    (false, 0 | 1) => 2,
                    (false, 2) => 3,
                    _ => return None,
                };
                if !simd && size == 1 && !(load && mode != 0) {
                    return None;
                }
                let off = sext(self.f(21, 15), 7) << scale;
                let base = self.xsp(n);
                o!(
                    self,
                    "{{uint64_t a={base}{};",
                    if mode == 1 { String::new() } else { format!("+(uint64_t)INT64_C({off})") }
                );
                let step = 1 << scale;
                for (t, at) in [(t, "a".to_string()), (t2, format!("a+{step}"))] {
                    if simd {
                        self.simd_access(load, scale, t, &at);
                    } else if !load {
                        let v = self.x(t);
                        o!(self, "k_w{}({at},{v});", 8 << scale);
                    } else {
                        // Read both before writing, because the base may be one of the targets.
                        let i = if at == "a" { 1 } else { 2 };
                        let sign = if size == 1 { "(uint64_t)(int32_t)" } else { "" };
                        o!(self, "uint64_t t{i}={sign}k_r{}({at});", 8 << scale);
                    }
                }
                if !simd && load {
                    self.set(t, true, "t1");
                    self.set(t2, true, "t2");
                }
                if mode & 1 == 1 {
                    let e = if mode == 1 { format!("a+(uint64_t)INT64_C({off})") } else { "a".into() };
                    self.set_sp(n, true, &e);
                }
                o!(self, "}}");
            }
            7 => {
                let opc = self.f(23, 22);
                if self.bit(24) {
                    let scale = if simd && opc & 2 != 0 { 4 } else { size };
                    let base = self.xsp(n);
                    let a = format!("{base}+{}u", self.f(21, 10) << scale);
                    self.access(simd, size, opc, t, &a)?;
                } else if !self.bit(21) {
                    let off = sext(self.f(20, 12), 9);
                    let base = self.xsp(n);
                    match self.f(11, 10) {
                        0 | 2 => self.access(simd, size, opc, t, &format!("{base}+(uint64_t)INT64_C({off})"))?,
                        mode => {
                            let pre = mode == 3;
                            o!(
                                self,
                                "{{uint64_t a={base}{};",
                                if pre { format!("+(uint64_t)INT64_C({off})") } else { String::new() }
                            );
                            self.access(simd, size, opc, t, "a")?;
                            let e = if pre { "a".into() } else { format!("a+(uint64_t)INT64_C({off})") };
                            self.set_sp(n, true, &e);
                            o!(self, "}}");
                        }
                    }
                } else if self.f(11, 10) == 2 {
                    let scale = if simd && opc & 2 != 0 { 4 } else { size };
                    if self.f(14, 14) == 0 {
                        return None;
                    }
                    let base = self.xsp(n);
                    let i = self.extended(self.rm(), self.f(15, 13), if self.bit(12) { scale } else { 0 });
                    self.access(simd, size, opc, t, &format!("{base}+{i}"))?;
                } else if self.f(11, 10) == 0 && !simd {
                    return self.atomic();
                } else {
                    return None;
                }
            }
            _ => return None,
        }
        Some(Flow::Next)
    }

    /// Exclusives, acquire/release and compare-and-swap. A store-exclusive becomes a compare-and-swap
    /// against the value its load saw, which works across threads.
    fn exclusive(&mut self) -> Option<Flow> {
        let (t, n, s, t2) = (self.rd(), self.rn(), self.rm(), self.f(14, 10));
        let size = self.f(31, 30);
        let w = 8 << size;
        let a = self.xsp(n);
        let (o2, l, o1) = (self.bit(23), self.bit(22), self.bit(21));
        if !o2 && o1 && size >= 2 {
            let w = if size == 3 { 64 } else { 32 };
            if l {
                o!(self, "{{uint64_t t1,t2;k_ldxp{w}(c,{a},&t1,&t2);");
                self.set(t, true, "t1");
                self.set(t2, true, "t2");
                o!(self, "}}");
            } else {
                let (v1, v2) = (self.x(t), self.x(t2));
                self.set(s, false, &format!("k_stxp{w}(c,{a},{v1},{v2})"));
            }
        } else if o2 && o1 {
            if t2 != 31 {
                return None;
            }
            let (cmp, new) = (self.x(s), self.x(t));
            self.set(s, true, &format!("k_cas{w}({a},{cmp},{new})"));
        } else if !o1 {
            match (l, o2) {
                (true, true) => self.set(t, true, &format!("k_lda{w}({a})")),
                (true, false) => self.set(t, true, &format!("k_ldx{w}(c,{a})")),
                (false, true) => {
                    let v = self.x(t);
                    o!(self, "k_stl{w}({a},{v});");
                }
                (false, false) => {
                    let v = self.x(t);
                    self.set(s, false, &format!("k_stx{w}(c,{a},{v})"));
                }
            }
        } else {
            return None;
        }
        Some(Flow::Next)
    }

    fn atomic(&mut self) -> Option<Flow> {
        let (t, n, s) = (self.rd(), self.rn(), self.rm());
        let (size, o3, opc) = (self.f(31, 30), self.bit(15), self.f(14, 12));
        let w = 8 << size;
        let a = self.xsp(n);
        if o3 && opc == 4 {
            self.set(t, true, &format!("k_lda{w}({a})")); // ldapr
            return Some(Flow::Next);
        }
        let v = self.x(s);
        let op = match (o3, opc) {
            (true, 0) => "swp",
            (false, _) => ["add", "clr", "eor", "set", "smax", "smin", "umax", "umin"][opc as usize],
            _ => return None,
        };
        self.set(t, true, &format!("k_{op}{w}({a},{v})"));
        Some(Flow::Next)
    }

    /// ld1..ld4, st1..st4 and the replicating loads.
    fn structures(&mut self) -> Option<Flow> {
        let (t, n, q, load, post) = (self.rd(), self.rn(), self.bit(30), self.bit(22), self.bit(23));
        if self.bit(31) || (!post && self.rm() != 0) {
            return None;
        }
        let base = self.xsp(n);
        let mut body = String::new();
        let bytes;
        if !self.bit(24) {
            let size = self.f(11, 10);
            let (regs, sel) = match self.f(15, 12) {
                0 => (4, 4),
                2 => (4, 1),
                4 => (3, 3),
                6 => (3, 1),
                7 => (1, 1),
                8 => (2, 2),
                10 => (2, 1),
                _ => return None,
            };
            if self.bit(21) || (size == 3 && !q && sel > 1) {
                return None;
            }
            let lanes = (if q { 16 } else { 8 }) >> size;
            bytes = regs * (if q { 16 } else { 8 });
            let mut k = 0;
            if load && !q {
                for r in 0..regs {
                    let v = self.v((t + r) % 32);
                    body += &format!("{v}=k_vd(0);");
                }
            }
            if sel == 1 {
                for r in 0..regs {
                    let v = self.v((t + r) % 32);
                    let at = format!("a+{}", r * (if q { 16 } else { 8 }));
                    body += &match (load, q) {
                        (true, true) => format!("{v}=k_rv({at});"),
                        (true, false) => format!("{v}=k_vd(k_r64({at}));"),
                        (false, true) => format!("k_wv({at},{v});"),
                        (false, false) => format!("k_w64({at},{v}.d[0]);"),
                    };
                }
            } else {
                for i in 0..lanes {
                    for r in 0..sel {
                        let v = self.v((t + r) % 32);
                        let f = U[size as usize];
                        body += &if load {
                            format!("{v}.{f}[{i}]=k_r{}(a+{k});", 8 << size)
                        } else {
                            format!("k_w{}(a+{k},{v}.{f}[{i}]);", 8 << size)
                        };
                        k += 1 << size;
                    }
                }
            }
        } else {
            let (opcode, r, s, size) = (self.f(15, 13), self.f(21, 21), self.f(12, 12), self.f(11, 10));
            let sel = ((opcode & 1) << 1 | r) + 1;
            if opcode >> 1 == 3 {
                if !load || s == 1 {
                    return None;
                }
                for i in 0..sel {
                    let v = self.v((t + i) % 32);
                    body += &format!(
                        "{{uint{0}_t e=k_r{0}(a+{1});K_DUP({v},{2},{3},e)}}",
                        8 << size,
                        i << size,
                        U[size as usize],
                        (if q { 16 } else { 8 }) >> size
                    );
                }
                bytes = sel << size;
            } else {
                let qq = q as u32;
                let (esz, idx) = match opcode >> 1 {
                    0 => (0, qq << 3 | s << 2 | size),
                    1 if size & 1 == 0 => (1, qq << 2 | s << 1 | size >> 1),
                    2 if size == 0 => (2, qq << 1 | s),
                    2 if size == 1 && s == 0 => (3, qq),
                    _ => return None,
                };
                for i in 0..sel {
                    let v = self.v((t + i) % 32);
                    let f = U[esz as usize];
                    body += &if load {
                        format!("{v}.{f}[{idx}]=k_r{}(a+{});", 8 << esz, i << esz)
                    } else {
                        format!("k_w{}(a+{},{v}.{f}[{idx}]);", 8 << esz, i << esz)
                    };
                }
                bytes = sel << esz;
            }
        }
        o!(self, "{{uint64_t a={base};{body}");
        if post {
            let m = self.rm();
            let step = if m == 31 { format!("{bytes}") } else { self.x(m) };
            self.set_sp(n, true, &format!("a+{step}"));
        }
        o!(self, "}}");
        Some(Flow::Next)
    }

    // ---- floating point and NEON ----
    fn simd(&mut self) -> Option<Flow> {
        let w = self.w;
        if self.f(28, 24) & 0b11110 == 0b11110 && !self.bit(31) | (self.f(28, 24) == 0b11110) && self.bit(28) && !(self.f(31, 30) == 1) {
            // scalar floating point: x0011110 and x0011111
            return self.fp();
        }
        if self.bit(31) {
            return None;
        }
        let scalar = self.bit(28);
        if scalar && !self.bit(30) {
            return None;
        }
        let q = scalar || self.bit(30);
        if !self.bit(24) {
            if !scalar && w & 0xbfe0_8c00 == 0x0e00_0000 {
                return self.table();
            }
            if !scalar && w & 0xbf20_8c00 == 0x0e00_0800 {
                return self.permute(q);
            }
            if !scalar && w & 0xbfe0_8400 == 0x2e00_0000 {
                let i = self.f(14, 11);
                if !q && i > 7 {
                    return None;
                }
                let (d, a, b) = (self.v(self.rd()), self.v(self.rn()), self.v(self.rm()));
                o!(self, "{d}=k_ext({a},{b},{i},{});", if q { 16 } else { 8 });
                return Some(Flow::Next);
            }
            if self.f(23, 21) == 0 && !self.bit(15) && self.bit(10) {
                return self.copy(scalar, q);
            }
            if !self.bit(21) {
                return None;
            }
            return match self.f(11, 10) {
                1 | 3 => self.three_same(scalar, q),
                0 => self.three_different(scalar, q),
                2 => match self.f(20, 17) {
                    0 => self.two_misc(scalar, q),
                    8 => self.across(scalar, q),
                    _ => None,
                },
                _ => None,
            };
        }
        if self.bit(10) && !self.bit(23) {
            return if self.f(22, 19) == 0 {
                if scalar {
                    None
                } else {
                    self.modified_imm(q)
                }
            } else {
                self.shift_imm(scalar, q)
            };
        }
        if !self.bit(10) {
            return self.by_element(scalar, q);
        }
        None
    }

    fn fp(&mut self) -> Option<Flow> {
        let (d, n, m) = (self.rd(), self.rn(), self.rm());
        let kind = self.f(23, 22);
        let dbl = match kind {
            0 => false,
            1 => true,
            _ if self.f(31, 24) == 0x9e && kind == 2 => false,         // fmov to or from the top half
            3 if self.f(21, 21) == 1 && self.f(14, 10) == 16 => false, // fcvt from half
            _ => return None,
        };
        let (f, size, t, sfx) = if dbl { ("g", 3, "double", "64") } else { ("f", 2, "float", "32") };
        let sf = self.bit(31);
        let (vn, vm) = (self.v(n), self.v(m));
        let (a, b) = (format!("{vn}.{f}[0]"), format!("{vm}.{f}[0]"));
        let put = |s: &mut Self, e: &str| s.set_v(d, size, &format!("k_from{sfx}({e})"));
        if self.bit(24) {
            if sf {
                return None;
            }
            let va = self.v(self.f(14, 10));
            let acc = format!("{va}.{f}[0]");
            let (neg_acc, neg_mul) = (self.bit(21), self.bit(21) != self.bit(15));
            let e = format!("k_fma{sfx}({}{a},{b},{}{acc})", if neg_mul { "-" } else { "" }, if neg_acc { "-" } else { "" });
            put(self, &e);
            return Some(Flow::Next);
        }
        if !self.bit(21) {
            // fixed-point conversions
            let fbits = 64 - self.f(15, 10);
            if !sf && fbits > 32 {
                return None;
            }
            let w = if sf { 64 } else { 32 };
            let scale = format!("k_pow2({fbits})");
            match self.f(20, 16) {
                2 => {
                    let x = self.s(n, sf);
                    put(self, &format!("({t})({t}){x}/({t}){scale}"))
                }
                3 => {
                    let x = self.r(n, sf);
                    put(self, &format!("({t})({t}){x}/({t}){scale}"))
                }
                24 => self.set(d, sf, &format!("(uint{w}_t)k_f2s{w}((double){a}*{scale})")),
                25 => self.set(d, sf, &format!("k_f2u{w}((double){a}*{scale})")),
                _ => return None,
            }
            return Some(Flow::Next);
        }
        match self.f(11, 10) {
            1..=3 if sf => return None,
            1 => {
                self.flags();
                o!(
                    self,
                    "if({})k_fcmp({a},{b},&fn,&fz,&fc,&fv);else k_nzcv({},&fn,&fz,&fc,&fv);",
                    cond(self.f(15, 12)),
                    self.f(3, 0)
                );
            }
            3 => {
                self.flags();
                let u = U[size as usize];
                let e = format!("{}?{vn}.{u}[0]:{vm}.{u}[0]", cond(self.f(15, 12)));
                self.set_v(d, size, &e);
            }
            2 => {
                let e = match self.f(15, 12) {
                    0 => format!("{a}*{b}"),
                    1 => format!("{a}/{b}"),
                    2 => format!("{a}+{b}"),
                    3 => format!("{a}-{b}"),
                    4 => format!("k_fmax{sfx}({a},{b})"),
                    5 => format!("k_fmin{sfx}({a},{b})"),
                    6 => format!("k_fmaxnm{sfx}({a},{b})"),
                    7 => format!("k_fminnm{sfx}({a},{b})"),
                    8 => format!("-({a}*{b})"),
                    _ => return None,
                };
                put(self, &e);
            }
            _ if self.bit(12) => {
                if sf || self.f(9, 5) != 0 {
                    return None;
                }
                self.set_v(d, size, &format!("UINT64_C({:#x})", fp_imm(self.f(20, 13), dbl)));
            }
            _ if self.bit(13) => {
                if sf || self.f(2, 0) != 0 {
                    return None;
                }
                self.flags();
                let b = if self.bit(3) { "0".to_string() } else { b };
                o!(self, "k_fcmp({a},{b},&fn,&fz,&fc,&fv);");
            }
            _ if self.bit(14) => {
                if sf {
                    return None;
                }
                let u = format!("{vn}.{}[0]", U[size as usize]);
                let sign = if dbl { "(UINT64_C(1)<<63)" } else { "0x80000000u" };
                match (kind, self.f(20, 15)) {
                    (0 | 1, 0) => self.set_v(d, size, &u),
                    (0 | 1, 1) => self.set_v(d, size, &format!("{u}&~{sign}")),
                    (0 | 1, 2) => self.set_v(d, size, &format!("{u}^{sign}")),
                    (0 | 1, 3) => put(self, &format!("__builtin_sqrt{}({a})", if dbl { "" } else { "f" })),
                    (1, 4) => self.set_v(d, 2, &format!("k_from32((float){a})")),
                    (0, 5) => self.set_v(d, 3, &format!("k_from64((double){a})")),
                    (0, 7) => self.set_v(d, 1, &format!("k_to_half({a})")),
                    (1, 7) => self.set_v(d, 1, &format!("k_to_half64({a})")),
                    (3, 4) => self.set_v(d, 2, &format!("k_from32(k_from_half({vn}.h[0]))")),
                    (3, 5) => self.set_v(d, 3, &format!("k_from64((double)k_from_half({vn}.h[0]))")),
                    (0 | 1, op @ 8..=15) if op != 13 => put(self, &round(op & 7, &a, dbl)?),
                    _ => return None,
                }
            }
            _ if self.f(15, 10) == 0 => {
                let w = if sf { 64 } else { 32 };
                let (mode, op) = (self.f(20, 19), self.f(18, 16));
                match (kind, mode, op) {
                    (2, 1, 6) if sf => self.set(d, true, &format!("{vn}.d[1]")),
                    (2, 1, 7) if sf => {
                        let (x, v) = (self.x(n), self.v(d));
                        o!(self, "{v}.d[1]={x};");
                    }
                    (2, ..) => return None,
                    (_, 0, 6) if sf == dbl => self.set(d, sf, &format!("{vn}.{}[0]", U[size as usize])),
                    (_, 0, 7) if sf == dbl => {
                        let x = self.x(n);
                        self.set_v(d, size, &x)
                    }
                    (_, 0, 2) => {
                        let x = self.s(n, sf);
                        put(self, &format!("({t}){x}"))
                    }
                    (_, 0, 3) => {
                        let x = self.r(n, sf);
                        put(self, &format!("({t}){x}"))
                    }
                    (_, _, 0 | 1 | 4 | 5) if op < 2 || mode == 0 => {
                        let r = if op >= 4 { 4 } else { mode };
                        let e = round(r, &a, dbl)?;
                        let s = if op & 1 == 0 { "s" } else { "u" };
                        self.set(d, sf, &format!("(uint{w}_t)k_f2{s}{w}({e})"));
                    }
                    _ => return None,
                }
            }
            _ => return None,
        }
        Some(Flow::Next)
    }

    /// `d.<f>[i] = e` for every lane. The result is built apart, because d may also be a source.
    fn lanes(&mut self, f: &str, count: u32, e: &str) {
        let d = self.v(self.rd());
        o!(self, "{{V r=k_vd(0);for(int i=0;i<{count};i++)r.{f}[i]={e};{d}=r;}}");
    }

    fn copy(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let imm5 = self.f(20, 16);
        if imm5 & 15 == 0 {
            return None;
        }
        let size = imm5.trailing_zeros();
        let i = imm5 >> (size + 1);
        let f = U[size as usize];
        let (d, n) = (self.rd(), self.rn());
        if scalar {
            if self.bit(29) || self.f(14, 11) != 0 {
                return None;
            }
            let a = self.v(n);
            self.set_v(d, size, &format!("{a}.{f}[{i}]"));
            return Some(Flow::Next);
        }
        let count = (if q { 16 } else { 8 }) >> size;
        if self.bit(29) {
            if !q {
                return None;
            }
            let (a, v) = (self.v(n), self.v(d));
            o!(self, "{v}.{f}[{i}]={a}.{f}[{}];", self.f(14, 11) >> size);
            return Some(Flow::Next);
        }
        match self.f(14, 11) {
            0 | 1 if size == 3 && !q => return None,
            0 => {
                let (a, v) = (self.v(n), self.v(d));
                o!(self, "{{{} e={a}.{f}[{i}];K_DUP({v},{f},{count},e)}}", UT[size as usize]);
            }
            1 => {
                let (a, v) = (self.x(n), self.v(d));
                o!(self, "{{{0} e=({0}){a};K_DUP({v},{f},{count},e)}}", UT[size as usize]);
            }
            3 if q => {
                let (a, v) = (self.x(n), self.v(d));
                o!(self, "{v}.{f}[{i}]=({}){a};", UT[size as usize]);
            }
            5 if size < 2 || (size == 2 && q) => {
                let a = self.v(n);
                self.set(d, q, &format!("(uint64_t)(int64_t){a}.{}[{i}]", I[size as usize]));
            }
            7 if (size == 3) == q => {
                let a = self.v(n);
                self.set(d, true, &format!("{a}.{f}[{i}]"));
            }
            _ => return None,
        }
        Some(Flow::Next)
    }

    fn table(&mut self) -> Option<Flow> {
        let (n, count, q) = (self.rn(), self.f(14, 13) + 1, self.bit(30));
        let list: Vec<_> = (0..count).map(|i| self.v((n + i) % 32)).collect();
        let (d, m) = (self.v(self.rd()), self.v(self.rm()));
        let (len, limit) = (if q { 16 } else { 8 }, count * 16);
        let other = if self.bit(12) { format!("{d}.b[i]") } else { "0".into() };
        o!(
            self,
            "{{V t[]={{{}}},r=k_vd(0);for(int i=0;i<{len};i++)r.b[i]={m}.b[i]<{limit}?t[{m}.b[i]>>4].b[{m}.b[i]&15]:{other};{d}=r;}}",
            list.join(",")
        );
        Some(Flow::Next)
    }

    fn permute(&mut self, q: bool) -> Option<Flow> {
        let size = self.f(23, 22);
        if size == 3 && !q {
            return None;
        }
        let count = (if q { 16 } else { 8 }) >> size;
        let half = count / 2;
        let (a, b, f) = (self.v(self.rn()), self.v(self.rm()), U[size as usize]);
        let e = match self.f(14, 12) {
            1 => format!("i<{half}?{a}.{f}[i*2]:{b}.{f}[(i-{half})*2]"),
            5 => format!("i<{half}?{a}.{f}[i*2+1]:{b}.{f}[(i-{half})*2+1]"),
            2 => format!("i&1?{b}.{f}[i-1]:{a}.{f}[i]"),
            6 => format!("i&1?{b}.{f}[i]:{a}.{f}[i+1]"),
            3 => format!("i&1?{b}.{f}[i/2]:{a}.{f}[i/2]"),
            7 => format!("i&1?{b}.{f}[i/2+{half}]:{a}.{f}[i/2+{half}]"),
            _ => return None,
        };
        self.lanes(f, count, &e);
        Some(Flow::Next)
    }

    fn three_same(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let (u, size, op) = (self.bit(29), self.f(23, 22), self.f(15, 11));
        let (a, b) = (self.v(self.rn()), self.v(self.rm()));
        let d = self.v(self.rd());
        if op >= 24 || (op == 3 && !scalar) {
            if op == 3 {
                let n = if q { 2 } else { 1 };
                let (x, y, z) = (format!("{a}.d[i]"), format!("{b}.d[i]"), format!("{d}.d[i]"));
                let e = match (u, size) {
                    (false, 0) => format!("{x}&{y}"),
                    (false, 1) => format!("{x}&~{y}"),
                    (false, 2) => format!("{x}|{y}"),
                    (false, _) => format!("{x}|~{y}"),
                    (true, 0) => format!("{x}^{y}"),
                    (true, 1) => format!("({z}&{x})|(~{z}&{y})"),
                    (true, 2) => format!("({z}&~{y})|({x}&{y})"),
                    (true, _) => format!("({z}&{y})|({x}&~{y})"),
                };
                self.lanes("d", n, &e);
                return Some(Flow::Next);
            }
            return self.three_same_fp(scalar, q, u, size, op);
        }
        if scalar && size != 3 && !matches!(op, 1 | 5 | 9 | 11 | 22) {
            return None;
        }
        if size == 3 && !q {
            return None;
        }
        let count = if scalar { 1 } else { (if q { 16 } else { 8 }) >> size };
        let z = size as usize;
        let (uf, sf, w) = (U[z], I[z], 8 << size);
        let f = if u { uf } else { sf };
        let su = if u { "u" } else { "s" };
        let (x, y) = (format!("{a}.{f}[i]"), format!("{b}.{f}[i]"));
        let (ux, uy, ud) = (format!("{a}.{uf}[i]"), format!("{b}.{uf}[i]"), format!("{d}.{uf}[i]"));
        let pair = |op: &str| {
            format!(
                "i<{0}?{op}({a}.{f}[i*2],{a}.{f}[i*2+1]):{op}({b}.{f}[(i-{0})*2],{b}.{f}[(i-{0})*2+1])",
                count / 2
            )
        };
        let e = match op {
            0 | 2 | 4 if size == 3 => return None,
            0 => format!("((int64_t){x}+{y})>>1"),
            2 => format!("((int64_t){x}+{y}+1)>>1"),
            4 => format!("((int64_t){x}-{y})>>1"),
            1 => format!("k_{su}qadd{w}({x},{y})"),
            5 => format!("k_{su}qsub{w}({x},{y})"),
            6 => format!("-(int64_t)({x}>{y})"),
            7 => format!("-(int64_t)({x}>={y})"),
            8 => format!("k_{su}shl({x},{b}.sb[i*{}],{w},0)", 1 << size),
            9 | 11 => format!("k_{su}qshl{w}({x},{b}.sb[i*{}],{})", 1 << size, op >> 1 & 1),
            10 => format!("k_{su}shl({x},{b}.sb[i*{}],{w},1)", 1 << size),
            12..=15 if size == 3 => return None,
            12 => format!("{x}>{y}?{x}:{y}"),
            13 => format!("{x}<{y}?{x}:{y}"),
            14 => format!("{x}>{y}?{x}-{y}:{y}-{x}"),
            15 => format!("{ud}+({x}>{y}?{x}-{y}:{y}-{x})"),
            16 => format!("{ux}{}{uy}", if u { "-" } else { "+" }),
            17 => format!("-(int64_t)({}{ux}{}{uy})", if u { "" } else { "0!=(" }, if u { "==" } else { "&" }) + if u { "" } else { ")" },
            18 | 19 if size == 3 => return None,
            18 => format!("{ud}{}(uint32_t){ux}*{uy}", if u { "-" } else { "+" }),
            19 if !u => format!("(uint32_t){ux}*{uy}"),
            19 if size == 0 => format!("k_pmul8({ux},{uy})"),
            20 | 21 if size == 3 || scalar => return None,
            20 => pair("K_MAX"),
            21 => pair("K_MIN"),
            22 if size == 1 || size == 2 => format!("k_sqdmulh{w}({a}.{sf}[i],{b}.{sf}[i],{})", u as u32),
            23 if !u && !scalar => format!("i<{0}?{a}.{uf}[i*2]+{a}.{uf}[i*2+1]:{b}.{uf}[(i-{0})*2]+{b}.{uf}[(i-{0})*2+1]", count / 2),
            _ => return None,
        };
        self.lanes(uf, count, &e);
        Some(Flow::Next)
    }

    fn three_same_fp(&mut self, scalar: bool, q: bool, u: bool, size: u32, op: u32) -> Option<Flow> {
        let (dbl, hi) = (size & 1 == 1, size & 2 != 0);
        if dbl && !q {
            return None;
        }
        let (f, uf, w) = if dbl { ("g", "d", 64) } else { ("f", "s", 32) };
        let count = if scalar { 1 } else { (if q { 128 } else { 64 }) / w };
        let (a, b, d) = (self.v(self.rn()), self.v(self.rm()), self.v(self.rd()));
        let (x, y, z) = (format!("{a}.{f}[i]"), format!("{b}.{f}[i]"), format!("{d}.{f}[i]"));
        let pair = |op: String| {
            format!(
                "i<{0}?{op}({a}.{f}[i*2],{a}.{f}[i*2+1]):{op}({b}.{f}[(i-{0})*2],{b}.{f}[(i-{0})*2+1])",
                count / 2
            )
        };
        if scalar && !matches!((op, u, hi), (28, ..) | (29, true, _) | (27 | 31, false, _) | (26, true, true)) {
            return None;
        }
        let abs = if dbl { "__builtin_fabs" } else { "__builtin_fabsf" };
        let mut field = f;
        let e = match (op, u, hi) {
            (24, false, _) => format!("k_f{}nm{w}({x},{y})", if hi { "min" } else { "max" }),
            (24, true, _) => pair(format!("k_f{}nm{w}", if hi { "min" } else { "max" })),
            (25, false, _) => format!("k_fma{w}({}{x},{y},{z})", if hi { "-" } else { "" }),
            (26, false, _) => format!("{x}{}{y}", if hi { "-" } else { "+" }),
            (26, true, false) => pair("K_ADD".into()),
            (26, true, true) => format!("{abs}({x}-{y})"),
            (27, false, false) => format!("k_fmulx{w}({x},{y})"),
            (27, true, false) => format!("{x}*{y}"),
            (28 | 29, ..) => {
                field = uf;
                let c = match (op, u, hi) {
                    (28, false, false) => format!("{x}=={y}"),
                    (28, true, false) => format!("{x}>={y}"),
                    (28, true, true) => format!("{x}>{y}"),
                    (29, true, _) => format!("{abs}({x}){}{abs}({y})", if hi { ">" } else { ">=" }),
                    _ => return None,
                };
                format!("-(int64_t)({c})")
            }
            (30, false, _) => format!("k_f{}{w}({x},{y})", if hi { "min" } else { "max" }),
            (30, true, _) => pair(format!("k_f{}{w}", if hi { "min" } else { "max" })),
            (31, false, _) => format!("k_{}{w}({x},{y})", if hi { "frsqrts" } else { "frecps" }),
            (31, true, false) => format!("{x}/{y}"),
            _ => return None,
        };
        self.lanes(field, count, &e);
        Some(Flow::Next)
    }

    fn three_different(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let (u, size, op) = (self.bit(29), self.f(23, 22), self.f(15, 12));
        let (a, b, d) = (self.v(self.rn()), self.v(self.rm()), self.v(self.rd()));
        if size == 3 {
            return None;
        }
        let z = size as usize;
        if scalar && !matches!(op, 9 | 11 | 13) {
            return None;
        }
        let count = if scalar { 1 } else { 8 >> size };
        let off = if q && !scalar { count } else { 0 };
        let f = if u { U } else { I };
        let wide = if u { UT } else { IT }[z + 1];
        let (x, y) = (format!("({wide}){a}.{}[i+{off}]", f[z]), format!("({wide}){b}.{}[i+{off}]", f[z]));
        let wx = format!("{a}.{}[i]", U[z + 1]);
        let acc = format!("{d}.{}[i]", U[z + 1]);
        let diff = format!("({x}>{y}?{x}-{y}:{y}-{x})");
        let e = match op {
            9 | 11 | 13 if !u && size > 0 => {
                let w = 16 << size;
                let mul = format!("k_sqdmull{w}({a}.{0}[i+{off}],{b}.{0}[i+{off}])", I[z]);
                let sacc = format!("{d}.{}[i]", I[z + 1]);
                match op {
                    9 => format!("k_sqadd{w}({sacc},{mul})"),
                    11 => format!("k_sqsub{w}({sacc},{mul})"),
                    _ => mul,
                }
            }
            0 => format!("{x}+{y}"),
            1 => format!("{wx}+{y}"),
            2 => format!("{x}-{y}"),
            3 => format!("{wx}-{y}"),
            4 | 6 => {
                // addhn, subhn and the rounding forms: keep the high half
                let w = 8 << size;
                let round = if u { format!("+(UINT64_C(1)<<{})", w - 1) } else { String::new() };
                let sign = if op == 4 { "+" } else { "-" };
                let wy = format!("{b}.{}[i]", U[z + 1]);
                let keep = if q { format!("{d}.d[0]") } else { "0".into() };
                o!(
                    self,
                    "{{V r=k_vd({keep});for(int i=0;i<{count};i++)r.{}[i+{off}]=({})(((uint64_t){wx}{sign}{wy}{round})>>{w});{d}=r;}}",
                    U[z],
                    UT[z]
                );
                return Some(Flow::Next);
            }
            5 => format!("{acc}+{diff}"),
            7 => diff,
            8 => format!("{acc}+({})({x}*{y})", UT[z + 1]),
            10 => format!("{acc}-({})({x}*{y})", UT[z + 1]),
            12 => format!("{x}*{y}"),
            14 if !u && size == 0 => format!("k_pmull8({a}.b[i+{off}],{b}.b[i+{off}])"),
            _ => return None,
        };
        self.lanes(U[z + 1], count, &e);
        Some(Flow::Next)
    }

    fn two_misc(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let (u, size, op) = (self.bit(29), self.f(23, 22), self.f(16, 12));
        let (a, d) = (self.v(self.rn()), self.v(self.rd()));
        let z = size as usize;
        let count = if scalar { 1 } else { (if q { 16 } else { 8 }) >> size };
        let full = size < 3 || q;
        let (x, sx) = (format!("{a}.{}[i]", U[z]), format!("{a}.{}[i]", I[z]));
        let mut field = U[z];
        let mut n = count;
        let int_scalar = !scalar || (size == 3 && matches!(op, 8..=11));
        let e = match (op, u) {
            (0, _) if !scalar && size + (u as u32) < 3 => {
                let per = (if u { 4 } else { 8 }) >> size;
                format!("{a}.{}[i^{}]", U[z], per - 1)
            }
            (1, false) if !scalar && size == 0 => format!("{a}.b[i^1]"),
            (2 | 6, _) if !scalar && size < 3 => {
                let f = if u { U } else { I }[z];
                field = U[z + 1];
                n = count / 2;
                let sum = format!("{a}.{f}[i*2]+(int64_t){a}.{f}[i*2+1]");
                if op == 6 {
                    format!("{d}.{}[i]+({sum})", U[z + 1])
                } else {
                    sum
                }
            }
            (4, false) if !scalar && size < 3 => format!("k_cls64((uint64_t)(int64_t){sx})-{}", 64 - (8 << size)),
            (4, true) if !scalar && size < 3 => format!("{x}?k_clz64((uint64_t){x}<<{}):{}", 64 - (8 << size), 8 << size),
            (5, false) if !scalar && size == 0 => format!("__builtin_popcount({x})"),
            (5, true) if !scalar && size == 0 => format!("~{x}"),
            (5, true) if !scalar && size == 1 => {
                n = if q { 16 } else { 8 };
                field = "b";
                format!("k_rbit32({a}.b[i])>>24")
            }
            (7, _) if full => format!("k_sq{}{}({sx})", if u { "neg" } else { "abs" }, 8 << size),
            (8, _) if int_scalar && full => format!("-(int64_t)({sx}{}0)", if u { ">=" } else { ">" }),
            (9, _) if int_scalar && full => format!("-(int64_t)({sx}{}0)", if u { "<=" } else { "==" }),
            (10, false) if int_scalar && full => format!("-(int64_t)({sx}<0)"),
            (11, false) if int_scalar && full => format!("{sx}<0?0-{x}:{x}"),
            (11, true) if int_scalar && full => format!("0-{x}"),
            (18 | 20, _) if size < 3 && (!scalar || (op, u) != (18, false)) => {
                // xtn, sqxtun, sqxtn, uqxtn
                let w = 8 << size;
                let lanes = if scalar { 1 } else { 8 >> size };
                let off = if q && !scalar { lanes } else { 0 };
                let keep = if q && !scalar { format!("{d}.d[0]") } else { "0".into() };
                let (wx, wsx) = (format!("{a}.{}[i]", U[z + 1]), format!("{a}.{}[i]", I[z + 1]));
                let e = match (op, u) {
                    (18, false) => wx,
                    (18, true) => format!("k_clamp({wsx},0,{}) ", (1i64 << w) - 1),
                    (20, false) => format!("k_clamp({wsx},{}LL,{})", -(1i64 << (w - 1)), (1i64 << (w - 1)) - 1),
                    _ => format!("{wx}>{0}u?{0}u:{wx}", (1u64 << w) - 1),
                };
                o!(
                    self,
                    "{{V r=k_vd({keep});for(int i=0;i<{lanes};i++)r.{}[i+{off}]=({})({e});{d}=r;}}",
                    U[z],
                    UT[z]
                );
                return Some(Flow::Next);
            }
            (19, true) if !scalar && size < 3 => {
                field = U[z + 1];
                n = 8 >> size;
                format!("({}){a}.{}[i+{}]<<{}", UT[z + 1], U[z], if q { n } else { 0 }, 8 << size)
            }
            _ => return self.two_misc_fp(scalar, q),
        };
        self.lanes(field, n, &e);
        Some(Flow::Next)
    }

    fn two_misc_fp(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let (u, hi, dbl, op) = (self.bit(29), self.bit(23), self.bit(22), self.f(16, 12));
        let (a, d) = (self.v(self.rn()), self.v(self.rd()));
        match (op, u, hi) {
            (22, false, false) if !scalar => {
                // fcvtn
                let (n, e) = if dbl {
                    (2, format!("k_from32((float){a}.g[i])"))
                } else {
                    (4, format!("k_to_half({a}.f[i])"))
                };
                let keep = if q { format!("{d}.d[0]") } else { "0".into() };
                let f = if dbl { "s" } else { "h" };
                o!(self, "{{V r=k_vd({keep});for(int i=0;i<{n};i++)r.{f}[i+{}]={e};{d}=r;}}", if q { n } else { 0 });
                return Some(Flow::Next);
            }
            (23, false, false) if !scalar => {
                if dbl {
                    self.lanes("g", 2, &format!("{a}.f[i+{}]", if q { 2 } else { 0 }));
                } else {
                    self.lanes("f", 4, &format!("k_from_half({a}.h[i+{}])", if q { 4 } else { 0 }));
                }
                return Some(Flow::Next);
            }
            _ => {}
        }
        if dbl && !q {
            return None;
        }
        let (f, uf, sf, w) = if dbl { ("g", "d", "sd", 64) } else { ("f", "s", "ss", 32) };
        let x = format!("{a}.{f}[i]");
        let t = if dbl { "double" } else { "float" };
        let mut field = f;
        let vector_only = matches!((op, hi), (15, true) | (24 | 25, _)) || (op == 31 && hi && u);
        if scalar && vector_only {
            return None;
        }
        let cmp = |c: &str| format!("-(int64_t)({x}{c}0)");
        let e = match (op, u, hi) {
            (12..=14, _, true) => {
                field = uf;
                match (op, u) {
                    (12, false) => cmp(">"),
                    (12, true) => cmp(">="),
                    (13, false) => cmp("=="),
                    (13, true) => cmp("<="),
                    (14, false) => cmp("<"),
                    _ => return None,
                }
            }
            (15, false, true) => format!("__builtin_fabs{}({x})", if dbl { "" } else { "f" }),
            (15, true, true) => format!("-{x}"),
            (24, false, false) => round(0, &x, dbl)?,
            (24, false, true) => round(1, &x, dbl)?,
            (24, true, false) => round(4, &x, dbl)?,
            (25, false, false) => round(2, &x, dbl)?,
            (25, false, true) => round(3, &x, dbl)?,
            (25, true, false) => round(6, &x, dbl)?,
            (25, true, true) => round(7, &x, dbl)?,
            (26..=28, ..) if !(op == 28 && hi) => {
                // fcvt with a rounding mode: n p m z a
                field = uf;
                let r = match (op, hi) {
                    (26, false) => 0,
                    (26, true) => 1,
                    (27, false) => 2,
                    (27, true) => 3,
                    _ => 4,
                };
                format!("k_f2{}{w}({})", if u { "u" } else { "s" }, round(r, &x, dbl)?)
            }
            (29, _, false) => format!("({t}){a}.{}[i]", if u { uf } else { sf }),
            (29, false, true) => format!("k_frecpe{w}({x})"),
            (29, true, true) => format!("k_frsqrte{w}({x})"),
            (31, true, true) => format!("__builtin_sqrt{}({x})", if dbl { "" } else { "f" }),
            _ => return None,
        };
        self.lanes(field, if scalar { 1 } else { (if q { 128 } else { 64 }) / w }, &e);
        Some(Flow::Next)
    }

    fn across(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let (u, size, op) = (self.bit(29), self.f(23, 22), self.f(16, 12));
        let a = self.v(self.rn());
        let d = self.rd();
        let z = size as usize;
        if scalar {
            let (dbl, hi) = (size & 1 == 1, size & 2 != 0);
            if !u {
                if op == 27 && size == 3 {
                    self.set_v(d, 3, &format!("{a}.d[0]+{a}.d[1]"));
                    return Some(Flow::Next);
                }
                return None;
            }
            let (f, w, sz) = if dbl { ("g", 64, 3) } else { ("f", 32, 2) };
            let name = match (op, hi) {
                (12, _) => format!("k_f{}nm{w}", if hi { "min" } else { "max" }),
                (13, false) => "K_ADD".into(),
                (15, _) => format!("k_f{}{w}", if hi { "min" } else { "max" }),
                _ => return None,
            };
            self.set_v(d, sz, &format!("k_from{w}({name}({a}.{f}[0],{a}.{f}[1]))"));
            return Some(Flow::Next);
        }
        if matches!(op, 12 | 15) && u {
            if !q || size & 1 == 1 {
                return None;
            }
            let name = format!("k_f{}{}32", if size & 2 != 0 { "min" } else { "max" }, if op == 12 { "nm" } else { "" });
            self.set_v(d, 2, &format!("k_from32({name}({name}({a}.f[0],{a}.f[1]),{name}({a}.f[2],{a}.f[3])))"));
            return Some(Flow::Next);
        }
        if size == 3 || (size == 2 && !q) {
            return None;
        }
        let count = (if q { 16 } else { 8 }) >> size;
        let f = if u { U } else { I }[z];
        let (step, out) = match op {
            3 => ("t+=e".to_string(), size + 1),
            27 if !u => ("t+=e".into(), size),
            10 => ("if(e>t)t=e".into(), size),
            26 => ("if(e<t)t=e".into(), size),
            _ => return None,
        };
        o!(self, "{{int64_t t={a}.{f}[0];for(int i=1;i<{count};i++){{int64_t e={a}.{f}[i];{step};}}");
        self.set_v(d, out, "(uint64_t)t");
        o!(self, "}}");
        Some(Flow::Next)
    }

    fn modified_imm(&mut self, q: bool) -> Option<Flow> {
        let (op, cmode) = (self.bit(29), self.f(15, 12));
        if self.bit(11) {
            return None;
        }
        let imm8 = (self.f(18, 16) << 5 | self.f(9, 5)) as u64;
        let rep32 = |v: u64| v | v << 32;
        let rep16 = |v: u64| rep32(v | v << 16);
        let imm = match cmode {
            0..=7 => rep32(imm8 << (8 * (cmode >> 1))),
            8..=11 => rep16(imm8 << (8 * (cmode >> 1 & 1))),
            12 => rep32(imm8 << 8 | 0xff),
            13 => rep32(imm8 << 16 | 0xffff),
            14 if !op => rep16(imm8 | imm8 << 8),
            14 => (0..8).fold(0, |a, i| if imm8 >> i & 1 == 1 { a | 0xff << (8 * i) } else { a }),
            _ if !op => rep32(fp_imm(imm8 as u32, false)),
            _ if q => fp_imm(imm8 as u32, true),
            _ => return None,
        };
        let d = self.v(self.rd());
        let modify = cmode < 12 && cmode & 1 == 1;
        for i in 0..2 {
            if i == 1 && !q {
                o!(self, "{d}.d[1]=0;");
            } else if modify {
                let (sign, v) = if op { ("&", !imm) } else { ("|", imm) };
                o!(self, "{d}.d[{i}]{sign}=UINT64_C({v:#x});");
            } else {
                let v = if op && cmode < 14 { !imm } else { imm };
                o!(self, "{d}.d[{i}]=UINT64_C({v:#x});");
            }
        }
        Some(Flow::Next)
    }

    fn shift_imm(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let (u, imm, op) = (self.bit(29), self.f(22, 16), self.f(15, 11));
        let size = 31 - self.f(22, 19).leading_zeros();
        let (z, w) = (size as usize, 8u32 << size);
        let (right, left) = (2 * w - imm, imm - w);
        let (a, d) = (self.v(self.rn()), self.v(self.rd()));
        let narrow = matches!(op, 16..=19);
        let long = op == 20;
        if narrow || long {
            if size == 3 || (scalar && (long || (!u && op < 18))) {
                return None;
            }
            let n = if scalar { 1 } else { 8 >> size };
            let off = if q && !scalar { n } else { 0 };
            if long {
                let f = if u { U } else { I }[z];
                self.lanes(U[z + 1], n, &format!("({})(int64_t){a}.{f}[i+{off}]<<{left}", UT[z + 1]));
                return Some(Flow::Next);
            }
            let signed = !(op >= 18 && u) && (op >= 18 || u);
            let src = format!("{a}.{}[i]", if signed { I } else { U }[z + 1]);
            let e = format!("k_{}shr({src},{right},{})", if signed { "s" } else { "u" }, op & 1);
            let e = match (op >= 18, u) {
                (false, false) => e,
                (false, true) => format!("k_clamp({e},0,{})", (1i64 << w) - 1),
                (true, false) => format!("k_clamp({e},{}LL,{})", -(1i64 << (w - 1)), (1i64 << (w - 1)) - 1),
                (true, true) => format!("k_uclamp({e},{}u)", (1u64 << w) - 1),
            };
            let keep = if q && !scalar { format!("{d}.d[0]") } else { "0".into() };
            o!(self, "{{V r=k_vd({keep});for(int i=0;i<{n};i++)r.{}[i+{off}]=({})({e});{d}=r;}}", U[z], UT[z]);
            return Some(Flow::Next);
        }
        if size == 3 && !q {
            return None;
        }
        let n = if scalar { 1 } else { (if q { 16 } else { 8 }) >> size };
        if op == 28 || op == 31 {
            // fixed-point conversions
            if size < 2 {
                return None;
            }
            let (f, t) = if size == 3 { ("g", "double") } else { ("f", "float") };
            let (su, i) = if u { ("u", U[z]) } else { ("s", I[z]) };
            if op == 28 {
                self.lanes(f, n, &format!("({t}){a}.{i}[i]/({t})k_pow2({right})"));
            } else {
                self.lanes(U[z], n, &format!("k_f2{su}{w}((double){a}.{f}[i]*k_pow2({right}))"));
            }
            return Some(Flow::Next);
        }
        if op == 14 || (op == 12 && u) {
            let (f, name) = match (op, u) {
                (12, _) => (I[z], "sqshlu"),
                (_, true) => (U[z], "uqshl"),
                _ => (I[z], "sqshl"),
            };
            let tail = if op == 12 { "" } else { ",0" };
            self.lanes(U[z], n, &format!("k_{name}{w}({a}.{f}[i],{left}{tail})"));
            return Some(Flow::Next);
        }
        if scalar && size != 3 {
            return None;
        }
        let (f, su) = if u { (U[z], "u") } else { (I[z], "s") };
        let (x, ux, acc) = (format!("{a}.{f}[i]"), format!("{a}.{}[i]", U[z]), format!("{d}.{}[i]", U[z]));
        let ones = if w == 64 { u64::MAX } else { (1 << w) - 1 };
        let e = match (op, u) {
            (0, _) => format!("k_{su}shr({x},{right},0)"),
            (2, _) => format!("{acc}+k_{su}shr({x},{right},0)"),
            (4, _) => format!("k_{su}shr({x},{right},1)"),
            (6, _) => format!("{acc}+k_{su}shr({x},{right},1)"),
            (8, true) => {
                let keep = if right == 64 { u64::MAX } else { ones & !(ones >> right) };
                format!("({acc}&UINT64_C({keep:#x}))|k_ushr({ux},{right},0)")
            }
            (10, false) => format!("(uint64_t){ux}<<{left}"),
            (10, true) => format!("({acc}&UINT64_C({:#x}))|(uint64_t){ux}<<{left}", (1u64 << left) - 1),
            _ => return None,
        };
        self.lanes(U[z], n, &e);
        Some(Flow::Next)
    }

    fn by_element(&mut self, scalar: bool, q: bool) -> Option<Flow> {
        let (u, size, op) = (self.bit(29), self.f(23, 22), self.f(15, 12));
        let (l, m, h) = (self.f(21, 21), self.f(20, 20), self.f(11, 11));
        let float = matches!(op, 1 | 5 | 9);
        if float && !(op != 9 && u) {
            let (f, w, idx) = match (size, l) {
                (2, _) => ("f", 32, h << 1 | l),
                (3, 0) if q => ("g", 64, h),
                _ => return None,
            };
            let (a, b, d) = (self.v(self.rn()), self.v(self.rm()), self.v(self.rd()));
            let (x, y) = (format!("{a}.{f}[i]"), format!("{b}.{f}[{idx}]"));
            let n = if scalar { 1 } else { (if q { 128 } else { 64 }) / w };
            let e = match op {
                1 => format!("k_fma{w}({x},{y},{d}.{f}[i])"),
                5 => format!("k_fma{w}(-{x},{y},{d}.{f}[i])"),
                _ if u => format!("k_fmulx{w}({x},{y})"),
                _ => format!("{x}*{y}"),
            };
            self.lanes(f, n, &e);
            return Some(Flow::Next);
        }
        if scalar && !matches!(op, 3 | 7 | 11 | 12 | 13) {
            return None;
        }
        let (rm, idx) = match size {
            1 => (self.f(19, 16), h << 2 | l << 1 | m),
            2 => (self.rm(), h << 1 | l),
            _ => return None,
        };
        let (a, b, d) = (self.v(self.rn()), self.v(rm), self.v(self.rd()));
        let z = size as usize;
        let n = if scalar { 1 } else { (if q { 16 } else { 8 }) >> size };
        match (op, u) {
            (3 | 7 | 11, false) => {
                let w = 16 << size;
                let (n, off) = if scalar { (1, 0) } else { (8 >> size, if q { 8 >> size } else { 0 }) };
                let mul = format!("k_sqdmull{w}({a}.{0}[i+{off}],{b}.{0}[{idx}])", I[z]);
                let acc = format!("{d}.{}[i]", I[z + 1]);
                let e = match op {
                    3 => format!("k_sqadd{w}({acc},{mul})"),
                    7 => format!("k_sqsub{w}({acc},{mul})"),
                    _ => mul,
                };
                self.lanes(U[z + 1], n, &e);
            }
            (0, true) | (4, true) | (8, false) => {
                let mul = format!("(uint32_t){a}.{0}[i]*{b}.{0}[{idx}]", U[z]);
                let acc = format!("{d}.{}[i]", U[z]);
                let e = match op {
                    0 => format!("{acc}+{mul}"),
                    4 => format!("{acc}-{mul}"),
                    _ => mul,
                };
                self.lanes(U[z], n, &e);
            }
            (2 | 6 | 10, _) => {
                let (f, t) = if u { (U[z], UT[z + 1]) } else { (I[z], IT[z + 1]) };
                let n = 8 >> size;
                let mul = format!("({})(({t}){a}.{f}[i+{}]*{b}.{f}[{idx}])", UT[z + 1], if q { n } else { 0 });
                let acc = format!("{d}.{}[i]", U[z + 1]);
                let e = match op {
                    2 => format!("{acc}+{mul}"),
                    6 => format!("{acc}-{mul}"),
                    _ => mul,
                };
                self.lanes(U[z + 1], n, &e);
            }
            (12 | 13, false) => {
                let w = 8 << size;
                self.lanes(U[z], n, &format!("k_sqdmulh{w}({a}.{0}[i],{b}.{0}[{idx}],{1})", I[z], op & 1));
            }
            _ => return None,
        }
        Some(Flow::Next)
    }
}

/// frint modes: n p m z a x(=n) - i(=n), with the encodings used by each caller folded together.
fn round(mode: u32, x: &str, dbl: bool) -> Option<String> {
    let f = if dbl { "" } else { "f" };
    Some(match mode {
        0 | 6 | 7 => format!("k_rint{}({x})", if dbl { 64 } else { 32 }),
        1 => format!("__builtin_ceil{f}({x})"),
        2 => format!("__builtin_floor{f}({x})"),
        3 => format!("__builtin_trunc{f}({x})"),
        4 => format!("__builtin_round{f}({x})"),
        _ => return None,
    })
}

fn fp_imm(i: u32, dbl: bool) -> u64 {
    let (sign, b6, low) = ((i >> 7) as u64, (i >> 6 & 1) as u64, (i & 63) as u64);
    if dbl {
        sign << 63 | (b6 ^ 1) << 62 | (if b6 == 1 { 0xff } else { 0 }) << 54 | low << 48
    } else {
        sign << 31 | (b6 ^ 1) << 30 | (if b6 == 1 { 0x1f } else { 0 }) << 25 | low << 19
    }
}
