use std::io::{BufRead, BufReader, Write};
use std::process::{Child, ChildStdin, Command, Stdio};
use std::sync::mpsc::{self, Receiver};
use std::sync::Mutex;
use std::thread;
use std::time::{Duration, Instant};

// How long an engine has to exit after `quit` before it is killed.
const QUIT_GRACE: Duration = Duration::from_millis(1000);

#[cfg(unix)]
extern "C" {
    fn signal(signum: i32, handler: usize) -> usize;
}

// Writing to an engine that has already exited must return an error. Rust's runtime ignores
// SIGPIPE for ordinary Rust programs, but this crate is linked into C++ and that setup never
// runs, so the write would kill the whole application instead.
#[cfg(unix)]
fn ignore_sigpipe() {
    const SIGPIPE: i32 = 13;
    const SIG_IGN: usize = 1;
    static ONCE: std::sync::Once = std::sync::Once::new();
    ONCE.call_once(|| unsafe {
        signal(SIGPIPE, SIG_IGN);
    });
}

#[cfg(not(unix))]
fn ignore_sigpipe() {}


use std::ffi::{CStr,CString};
use std::os::raw::{c_char, c_int};

// Output is read on a background thread and queued, and stdin sits behind its own lock, so one
// thread can wait for engine output while another sends "stop".
pub struct ChessEngine {
    process: Mutex<Child>,
    stdin: Mutex<ChildStdin>,
    lines: Mutex<Receiver<String>>,
}



impl ChessEngine {

    pub fn create(path: &str) -> std::io::Result<Self> {
        ignore_sigpipe();

        let mut cmd = Command::new(path);
        cmd.stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::null());

        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            const CREATE_NO_WINDOW: u32 = 0x08000000;
            cmd.creation_flags(CREATE_NO_WINDOW);
        }

        let mut child = cmd.spawn()?;
    
        let stdin = child
            .stdin
            .take()
            .ok_or_else(|| std::io::Error::new(std::io::ErrorKind::Other, "Failed to open stdin"))?;

        let stdout = child
            .stdout
            .take()
            .ok_or_else(|| std::io::Error::new(std::io::ErrorKind::Other, "Failed to open stdout"))?;

        let (sender, lines) = mpsc::channel();
        thread::spawn(move || {
            for line in BufReader::new(stdout).lines() {
                match line {
                    Ok(line) => {
                        if sender.send(line).is_err() {
                            break;
                        }
                    }
                    Err(_) => break,
                }
            }
        });



        Ok(Self {
            process: Mutex::new(child),
            stdin: Mutex::new(stdin),
            lines: Mutex::new(lines),
        })
    }



    pub fn send(&self, content: &str) -> std::io::Result<()> {
        let mut stdin = self.stdin.lock().unwrap();
        writeln!(stdin, "{}", content)?;
        stdin.flush()?;
        Ok(())
    }

    /// Shuts the engine down and reaps its process. Never waits on the engine's own
    /// schedule: an engine busy in a search may ignore `quit` until the search ends,
    /// which can be minutes at high depth.
    pub fn close(&self) -> std::io::Result<()> {
        // 1. Stop any running search (it answers with a bestmove at once; the reader
        //    thread drops that line when nobody is waiting for it), then ask it to quit.
        let _ = self.send("stop");
        let _ = self.send("quit");

        // 2. Reap it if it leaves within the grace period. The lock is only held while
        //    polling, so a concurrent kill() is never blocked for long.
        let mut process = self.process.lock().unwrap();
        let deadline = Instant::now() + QUIT_GRACE;
        loop {
            if process.try_wait()?.is_some() {
                return Ok(());
            }
            if Instant::now() >= deadline {
                break;
            }
            thread::sleep(Duration::from_millis(10));
        }

        // 3. It ignored quit. Kill it: this also closes its output, which ends any read
        //    still waiting for a bestmove. Then reap it.
        let _ = process.kill();
        process.wait().map(|_| ())
    }

    pub fn kill(&self) {
        let _ = self.process.lock().unwrap().kill();
    }

    pub fn read_line(&self) -> std::io::Result<String> {
        let lines = self.lines.lock().unwrap();
        lines.recv().map_err(|_| {
            std::io::Error::new(
                std::io::ErrorKind::UnexpectedEof,
                "Engine closed unexpectedly",
            )
        })
    }

    pub fn read_until(&self, prefix: &str) -> std::io::Result<String> {
        loop {
            let line = self.read_line()?;
            let trimmed = line.trim();

            // If the line starts with what we want (e.g., "bestmove"), return it!
            if trimmed.starts_with(prefix) {
                return Ok(trimmed.to_string());
            }
        }
    }

}


impl ChessEngine {

    pub fn read_all_until(&self, prefix: &str) -> std::io::Result<String> {
        let mut all = String::new();

        loop {
            let line = self.read_line()?;
            let done = line.trim().starts_with(prefix);
            all.push_str(&line);
            all.push('\n');

            if done {
                return Ok(all);
            }
        }
    }

}


#[no_mangle]
pub extern "C" fn chess_engine_launch(path: *const c_char) -> *mut ChessEngine {
        if path.is_null() {
            return std::ptr::null_mut();
        }

        let c_str = unsafe {
            CStr::from_ptr(path)
        };

        let path_str = match c_str.to_str() {
            Ok(s) => s,
            Err(_) => return std::ptr::null_mut(),
        };

        match ChessEngine::create(path_str) {
            Ok(engine) => Box::into_raw(Box::new(engine)),
            Err(_) => std::ptr::null_mut(),
        }

}



#[no_mangle]
pub extern "C" fn chess_engine_send(engine: *mut ChessEngine, content: *const c_char) -> c_int {
    if engine.is_null() || content.is_null() {
        return -1;
    }

    let c_str = unsafe {
        CStr::from_ptr(content)
    };

    let content_str = match c_str.to_str() {
        
        Ok(s) => s,
        Err(_) => return -1,
    };
    // println!("Sending to engine: {} (println by rust lib file)", content_str);

    let engine = unsafe {
        &*engine
    };
    match engine.send(content_str) {
        Ok(_) => return  0,
        Err(_) => return -1,
    }


}




#[no_mangle]
pub extern "C" fn chess_engine_read_all_until(engine: *mut ChessEngine, prefix: *const c_char) -> *mut c_char {
    if engine.is_null() || prefix.is_null() {
        return std::ptr::null_mut();
    }

    let c_str = unsafe {
        CStr::from_ptr(prefix)
    };

    let prefix_str = match c_str.to_str() {
        Ok(s) => s,
        Err(_) => return std::ptr::null_mut(),
    };

    let engine = unsafe {
        &*engine
    };
    match engine.read_all_until(prefix_str) {
        Ok(result) => match CString::new(result) {
            Ok(s_c) => s_c.into_raw(),
            Err(_) => std::ptr::null_mut(),
        }
        Err(_) => std::ptr::null_mut(),
    }

}


#[no_mangle]
pub extern "C" fn chess_engine_read_line(engine: *mut ChessEngine) -> *mut c_char {
    if engine.is_null() {
        return std::ptr::null_mut();
    }

    let engine = unsafe {
        &*engine
    };
    match engine.read_line() {
        Ok(result) => match CString::new(result) {
            Ok(s_c) => s_c.into_raw(),
            Err(_) => std::ptr::null_mut(),
        }
        Err(_) => std::ptr::null_mut(),
    }

}


#[no_mangle]
pub extern "C" fn chess_engine_read_until(engine: *mut ChessEngine, prefix: *const c_char) -> *mut c_char {
    if engine.is_null() || prefix.is_null() {
        return std::ptr::null_mut();
    }

    let c_str = unsafe {
        CStr::from_ptr(prefix)
    };

    let prefix_str = match c_str.to_str() {
        Ok(s) => s,
        Err(_) => return std::ptr::null_mut(),
    };

    let engine = unsafe {
        &*engine
    };
    match engine.read_until(prefix_str) {
        Ok(result) => match CString::new(result) {
            Ok(s_c) => s_c.into_raw(),
            Err(_) => std::ptr::null_mut(),
        }
        Err(_) => std::ptr::null_mut(),
    }

}


#[no_mangle]
pub extern "C" fn chess_engine_terminate(engine: *mut ChessEngine) -> c_int {
    if engine.is_null() {
        return -1;
    }

    let engine = unsafe {
        &*engine
    };
    match engine.close() {
        Ok(_) => 0,
        Err(_) => -1,
    }

}

#[no_mangle]
pub extern "C" fn chess_engine_kill(engine: *mut ChessEngine) {
    if !engine.is_null() {
        unsafe { (*engine).kill() };
    }
}

#[no_mangle]
pub extern "C" fn chess_engine_destroy(engine: *mut ChessEngine) {
    if !engine.is_null() {
        unsafe {
            let _ = Box::from_raw(engine);
        }
    
    }
}


#[no_mangle]
pub extern "C" fn chess_engine_free_string(s: *mut c_char) {
    if !s.is_null() {
        unsafe {
            let _ = CString::from_raw(s);
        }
    }
}





#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_engine_lifecycle() {
        // IMPORTANT: Replace this string with the actual path to your chess engine.
        // If it is in the same directory, use "./stockfish" (Linux/Mac) or "./stockfish.exe" (Windows).
        // If it is in your system PATH, just using "stockfish" works.
        let engine_path = if cfg!(target_os = "windows") {
            "C:/Users/wangt/Downloads/patricia_v3.exe"
        } else {
            "/home/wt/Documents/igel/igel"
        };

        let engine = ChessEngine::create(engine_path)
            .expect("Failed to start engine");

        // 1. Initialize the engine
        engine.send("uci").unwrap();
        engine.read_until("uciok").expect("Failed to get uciok");

        // 2. Ping the engine to ensure it is fully loaded and ready
        engine.send("isready").unwrap();
        engine.read_until("readyok").expect("Failed to get readyok");

        // 3. Set up the board: Standard starting position, then play e2-e4
        engine.send("position startpos moves e2e4").unwrap();

        // 4. Tell the engine to calculate for 100 milliseconds
        engine.send("go movetime 100").unwrap();

        // 5. Wait for the engine to finish and output its best move
        let best_move_line = engine.read_until("bestmove").expect("Failed to get bestmove");
        
        // When using `cargo test -- --nocapture`, you will see this output:
        println!("The engine's response to e2e4 was: {}", best_move_line);

        // Verify the engine actually returned a valid bestmove format
        assert!(best_move_line.starts_with("bestmove"));
        
        // Clean up
        engine.close().unwrap();
    }
    #[test]
    fn test_invalid_path_fails_gracefully() {
        // We try to open a path that definitely doesn't exist.
        // The create() function should return an Err, not crash the program.
        let result = ChessEngine::create("/path/that/definitely/does/not/exist/fake_engine");
        
        // Assert that the Result is an Err
        assert!(result.is_err(), "Engine creation should have failed, but it succeeded!");
    }
}
