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







}











