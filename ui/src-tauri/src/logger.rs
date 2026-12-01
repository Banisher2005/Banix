use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::PathBuf;
use std::sync::Mutex;
use std::time::{SystemTime, UNIX_EPOCH};

static LOG_LOCK: Mutex<()> = Mutex::new(());
const MAX_LOG_BYTES: u64 = 2 * 1024 * 1024;
const MAX_BACKUPS: usize = 3;

pub fn default_logs_dir() -> PathBuf {
    if let Ok(local_app_data) = std::env::var("LOCALAPPDATA") {
        if !local_app_data.is_empty() {
            return PathBuf::from(local_app_data).join("Banix").join("logs");
        }
    }
    std::env::temp_dir().join("Banix").join("logs")
}

pub fn log_line(level: &str, component: &str, msg: &str) {
    let _guard = match LOG_LOCK.lock() {
        Ok(g) => g,
        Err(poisoned) => poisoned.into_inner(),
    };

    let dir = default_logs_dir();
    let _ = fs::create_dir_all(&dir);
    let log_path = dir.join("banix-ui.log");

    if let Ok(meta) = fs::metadata(&log_path) {
        if meta.len() >= MAX_LOG_BYTES {
            for i in (1..=MAX_BACKUPS).rev() {
                let dst = dir.join(format!("banix-ui.log.{i}"));
                let src = if i == 1 {
                    log_path.clone()
                } else {
                    dir.join(format!("banix-ui.log.{}", i - 1))
                };
                let _ = fs::remove_file(&dst);
                if src.exists() {
                    let _ = fs::rename(&src, &dst);
                }
            }
        }
    }

    let ms = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_millis())
        .unwrap_or(0);
    if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(&log_path) {
        let _ = writeln!(f, "{ms} [{level}] [{component}] {msg}");
    }
}
