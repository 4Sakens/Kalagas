use kalagas_lift::{elf::Elf, lift};
use std::{fs, path::Path, process::ExitCode};

const HELP: &str = "kalagas-lift: ARM64 Android libraries to portable C

  kalagas-lift scan FILE.so          how much can be lifted, as JSON
  kalagas-lift lift FILE.so... FOLDER
                                     write C files, tables and memory images; put dependencies first
  kalagas-lift words FILE OUT.c      test helper: lift single instructions (hex, one per line)";

fn json(list: &[String]) -> String {
    let items: Vec<_> = list
        .iter()
        .map(|s| {
            format!(
                "\"{}\"",
                s.chars()
                    .filter(|c| !c.is_control())
                    .collect::<String>()
                    .replace('\\', "\\\\")
                    .replace('"', "\\\"")
            )
        })
        .collect();
    format!("[{}]", items.join(","))
}

fn report(s: &lift::Stats) -> String {
    let bad: usize = s.unknown.values().sum();
    let mut top: Vec<_> = s.unknown.iter().collect();
    top.sort_by_key(|(w, n)| (std::cmp::Reverse(**n), **w));
    let top: Vec<_> = top.iter().take(20).map(|(w, n)| format!("{{\"word\":\"{w:08x}\",\"count\":{n}}}")).collect();
    format!(
        "{{\"functions\":{},\"functions_complete\":{},\"instructions\":{},\"unsupported\":{bad},\"unsupported_top\":[{}],\"gles3\":{},\"imports\":{},\"imports_missing\":{}}}",
        s.functions,
        s.functions - s.incomplete.len(),
        s.instructions,
        top.join(","),
        s.imports.iter().any(|n| lift::gles3(n)),
        json(&s.imports),
        json(&s.missing)
    )
}

fn run() -> Result<(), String> {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let read = |p: &str| fs::read(p).map_err(|e| format!("{p}: {e}"));
    let write = |p: &Path, b: &[u8]| fs::write(p, b).map_err(|e| format!("{}: {e}", p.display()));
    match args.iter().map(String::as_str).collect::<Vec<_>>()[..] {
        ["scan", file] => println!("{}", report(&lift::scan(Elf::parse(&read(file)?)?))),
        ["lift", ref files @ .., folder] if !files.is_empty() => {
            let mut modules = vec![];
            for file in files {
                let name = Path::new(file).file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
                modules.push((name, Elf::parse(&read(file)?).map_err(|e| format!("{file}: {e}"))?));
            }
            let out = lift::lift(&modules);
            fs::create_dir_all(folder).map_err(|e| format!("{folder}: {e}"))?;
            for (name, data) in &out.files {
                write(&Path::new(folder).join(name), data)?;
            }
            println!("{}", report(&out.stats));
        }
        ["words", file, out] => {
            let text = String::from_utf8(read(file)?).map_err(|e| e.to_string())?;
            let list = text
                .split_whitespace()
                .map(|w| u32::from_str_radix(w, 16).map_err(|e| format!("{w}: {e}")))
                .collect::<Result<Vec<_>, _>>()?;
            let (c, unknown) = lift::words(&list);
            write(Path::new(out), c.as_bytes())?;
            for w in unknown {
                println!("{w:08x}");
            }
        }
        ["--version"] => println!("{}", env!("CARGO_PKG_VERSION")),
        ["--help" | "-h"] | [] => println!("{HELP}"),
        _ => return Err(format!("unknown arguments\n\n{HELP}")),
    }
    Ok(())
}

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("error: {e}");
            ExitCode::from(2)
        }
    }
}
