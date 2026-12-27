//! Child programs inherit the desktop's process group, output fd, and affinity.
//! The kernel also kills a stopped tool if its supervisor disappears.
use serde_json::{json, Value};
use std::sync::atomic::{AtomicBool, Ordering};
use std::{
    io::{self, Read, Seek},
    os::unix::process::{CommandExt, ExitStatusExt},
    process::{Command, Stdio},
    thread,
    time::{Duration, Instant},
};
static CANCEL: AtomicBool = AtomicBool::new(false);
extern "C" fn cancel(_: libc::c_int) {
    CANCEL.store(true, Ordering::Relaxed);
}
fn parent(pid: u32) -> io::Result<()> {
    unsafe {
        if libc::prctl(libc::PR_SET_PDEATHSIG, libc::SIGKILL) != 0 || libc::getppid() as u32 != pid
        {
            return Err(io::Error::from_raw_os_error(libc::ESRCH));
        }
    }
    Ok(())
}
fn limit(resource: libc::__rlimit_resource_t, soft: u64, hard: u64) -> io::Result<()> {
    let mut cur = libc::rlimit {
        rlim_cur: 0,
        rlim_max: 0,
    };
    unsafe {
        if libc::getrlimit(resource, &mut cur) != 0 {
            return Err(io::Error::last_os_error());
        }
        let max = hard.min(cur.rlim_max);
        let new = libc::rlimit {
            rlim_cur: soft.min(max),
            rlim_max: max,
        };
        if libc::setrlimit(resource, &new) != 0 {
            return Err(io::Error::last_os_error());
        }
    }
    Ok(())
}
pub fn stage() -> io::Result<()> {
    let mut args = std::env::args_os().skip(2);
    let memory = args
        .next()
        .and_then(|s| s.to_str()?.parse::<u64>().ok())
        .ok_or(io::ErrorKind::InvalidInput)?;
    limit(libc::RLIMIT_AS, memory, memory)?;
    let program = args.next().ok_or(io::ErrorKind::InvalidInput)?;
    Err(Command::new(program).args(args).exec())
}
fn pressure(floor: u64) -> bool {
    std::fs::read_to_string("/proc/meminfo")
        .ok()
        .and_then(|s| {
            s.lines().find_map(|l| {
                l.strip_prefix("MemAvailable:")?
                    .split_whitespace()
                    .next()?
                    .parse::<u64>()
                    .ok()
            })
        })
        .is_some_and(|v| v < floor * 1024)
}
fn run() -> io::Result<Value> {
    let mut args = std::env::args_os().skip(2);
    let mut next = || {
        args.next()
            .and_then(|s| s.to_str()?.parse::<u64>().ok())
            .ok_or(io::ErrorKind::InvalidInput)
    };
    let parent_id = next()? as u32;
    parent(parent_id)?;
    let percent = next()?.clamp(5, 100);
    let memory = next()?.clamp(512, 8192) * 1024 * 1024;
    let ms = next()?.clamp(1, 3600000);
    let cpu = (ms / 1000).max(1);
    let program = args.next().ok_or(io::ErrorKind::InvalidInput)?;
    let mut errors = tempfile::tempfile()?;
    if pressure(384) {
        return Ok(json!({"stop":"memory"}));
    }
    let mut cmd = Command::new(program);
    cmd.args(args)
        .stdin(Stdio::null())
        .stderr(errors.try_clone()?)
        .env("OMP_THREAD_LIMIT", "1")
        .env("OMP_NUM_THREADS", "1")
        .env("OPENBLAS_NUM_THREADS", "1");
    let pid = std::process::id();
    unsafe {
        cmd.pre_exec(move || {
            parent(pid)?;
            libc::nice(19);
            limit(libc::RLIMIT_AS, memory, memory)?;
            limit(libc::RLIMIT_FSIZE, 256 << 20, 256 << 20)?;
            limit(libc::RLIMIT_CPU, cpu, cpu + 1)
        });
    }
    let mut child = cmd.spawn()?;
    let start = Instant::now();
    let wall = Duration::from_millis(ms.max(1000) * 100 / percent + 5000);
    loop {
        if let Some(status) = child.try_wait()? {
            errors.rewind()?;
            let mut data = vec![];
            errors.take(4096).read_to_end(&mut data)?;
            return Ok(
                json!({"code":status.code().unwrap_or_else(||-status.signal().unwrap_or(1)),"stderr":data}),
            );
        }
        let stop = if CANCEL.load(Ordering::Relaxed) {
            Some("cancel")
        } else if start.elapsed() > wall {
            Some("timeout")
        } else if pressure(256) {
            Some("memory")
        } else {
            None
        };
        if let Some(reason) = stop {
            let _ = child.kill();
            child.wait()?;
            return Ok(json!({"stop":reason}));
        }
        thread::sleep(Duration::from_millis(50));
        if percent < 100 && child.try_wait()?.is_none() {
            unsafe {
                libc::kill(child.id() as i32, libc::SIGSTOP);
            }
            let mut rest_us = 50000u64 * (100 - percent) as u64 / percent as u64;
            while rest_us > 0 && !CANCEL.load(Ordering::Relaxed) {
                let slice = rest_us.min(50000);
                thread::sleep(Duration::from_micros(slice));
                rest_us -= slice;
            }
            unsafe {
                libc::kill(child.id() as i32, libc::SIGCONT);
            }
        }
    }
}
pub fn tool() {
    // Reap the child even when it is suspended. SIGKILL via PDEATHSIG remains
    // the last resort if the supervisor itself cannot service SIGTERM.
    unsafe {
        libc::signal(libc::SIGTERM, cancel as *const () as libc::sighandler_t);
    }
    let result = run().unwrap_or_else(|e| json!({"error":e.to_string()}));
    eprintln!("{result}");
}
