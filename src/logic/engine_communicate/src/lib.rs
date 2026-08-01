use std::io::{BufRead, BufReader, Write};
use std::process::{Child, ChildStdin, ChildStdout, Command, Stdio};

pub struct ChessEngine {
    process: Child,
    pub stdin: ChildStdin,
    pub stdout_reader: BufReader<ChildStdout>,
}



impl ChessEngine {

    pub fn create(path: &str) -> std::io::Result<Self> {

        let mut child = Command::new(path)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::null())
            .spawn()?;
    
        let stdin = child
            .stdin
            .take()
            .ok_or_else(|| std::io::Error::new(std::io::ErrorKind::Other, "Failed to open stdin"))?;

        let stdout = child
            .stdout
            .take()
            .ok_or_else(|| std::io::Error::new(std::io::ErrorKind::Other, "Failed to open stdout"))?;

        let stdout_reader = BufReader::new(stdout);



        Ok(Self {
            process: child,
            stdin,
            stdout_reader,
        })
    }



    pub fn send(&mut self, content: &str) -> std::io::Result<()> {
        writeln!(self.stdin, "{}", content)?;
        self.stdin.flush()?;
        Ok(())
    }

    pub fn close(&mut self) -> std::io::Result<()> {
        // 1. The Polite Request: Tell the engine to quit via UCI protocol
        let _ = writeln!(self.stdin, "quit");
        let _ = self.stdin.flush();

        // 2. The Reap: Wait for the engine process to exit naturally
        // This blocks until the child process finishes and cleans up OS resources.
        match self.process.wait() {
            Ok(status) => {
                println!("Engine exited cleanly with status: {}", status);
                Ok(())
            }
            Err(_) => {
                // 3. The Forceful End: If waiting fails, forcefully kill the process
                println!("Engine did not exit cleanly. Forcing shutdown...");
                self.process.kill()?;
                
                // Always call wait() after kill() to clean up the zombie process
                self.process.wait().map(|_| ())
            }
        }
    }
    pub fn read_until(&mut self, prefix: &str) -> std::io::Result<String> {
        use std::io::BufRead; // Ensure BufRead is in scope for .read_line()
        let mut line = String::new();

        loop {
            line.clear();
            let bytes_read = self.stdout_reader.read_line(&mut line)?;
            
            if bytes_read == 0 {
                // 0 bytes read means the engine closed the pipe unexpectedly
                return Err(std::io::Error::new(
                    std::io::ErrorKind::UnexpectedEof,
                    "Engine closed unexpectedly",
                ));
            }

            let trimmed = line.trim();
            
            // If the line starts with what we want (e.g., "bestmove"), return it!
            if trimmed.starts_with(prefix) {
                return Ok(trimmed.to_string());
            }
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
            "stockfish"
        };

        let mut engine = ChessEngine::create(engine_path)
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








