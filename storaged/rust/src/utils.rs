// Copyright (C) 2026 The Android Open Source Project
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#[cfg(target_os = "android")]
use storaged_aidl_interface::aidl::android::os::storaged::UidInfo::UidInfo;

#[cfg(target_os = "android")]
pub fn cmp_uid_info(l: &UidInfo, r: &UidInfo) -> std::cmp::Ordering {
    // Compare background I/O first.
    for i in (0..2).rev() {
        let l_io = l.io.get(i);
        let r_io = r.io.get(i);
        let l_bytes = l_io.map(|x| x.readBytes + x.writeBytes).unwrap_or(0);
        let r_bytes = r_io.map(|x| x.readBytes + x.writeBytes).unwrap_or(0);
        let l_chars = l_io.map(|x| x.rchar + x.wchar).unwrap_or(0);
        let r_chars = r_io.map(|x| x.rchar + x.wchar).unwrap_or(0);

        if l_bytes != r_bytes {
            return r_bytes.cmp(&l_bytes); // descending order
        }
        if l_chars != r_chars {
            return r_chars.cmp(&l_chars); // descending order
        }
    }
    l.name.cmp(&r.name)
}

#[cfg(target_os = "android")]
pub fn sort_running_uids_info(uids: &mut [UidInfo]) {
    uids.sort_by(cmp_uid_info);
}

// Logging functions
#[cfg(target_os = "android")]
pub fn log_console_running_uids_info(uids: &[UidInfo], flag_dump_task: bool) {
    println!(
        "name/uid fg_rchar fg_wchar fg_rbytes fg_wbytes bg_rchar bg_wchar bg_rbytes bg_wbytes fg_fsync bg_fsync"
    );

    let empty_io =
        storaged_aidl_interface::aidl::android::os::storaged::IoStats::IoStats::default();

    for uid in uids {
        let fg_io = uid.io.first().unwrap_or(&empty_io);
        let bg_io = uid.io.get(1).unwrap_or(&empty_io);
        println!(
            "{} {} {} {} {} {} {} {} {} {} {}",
            uid.name,
            fg_io.rchar,
            fg_io.wchar,
            fg_io.readBytes,
            fg_io.writeBytes,
            bg_io.rchar,
            bg_io.wchar,
            bg_io.readBytes,
            bg_io.writeBytes,
            fg_io.fsync,
            bg_io.fsync
        );
        if flag_dump_task {
            for task in &uid.tasks {
                let task_fg_io = task.io.first().unwrap_or(&empty_io);
                let task_bg_io = task.io.get(1).unwrap_or(&empty_io);
                println!(
                    "-> {} {} {} {} {} {} {} {} {} {} {}",
                    task.comm,
                    task_fg_io.rchar,
                    task_fg_io.wchar,
                    task_fg_io.readBytes,
                    task_fg_io.writeBytes,
                    task_bg_io.rchar,
                    task_bg_io.wchar,
                    task_bg_io.readBytes,
                    task_bg_io.writeBytes,
                    task_fg_io.fsync,
                    task_bg_io.fsync
                );
            }
        }
    }
}

pub fn log_console_perf_history(perf_history: &[i32]) {
    if perf_history.len() < 3
        || perf_history[0] < 0
        || perf_history[1] < 0
        || perf_history[2] < 0
        || (perf_history.len() as u64)
            != (perf_history[0] as u64) + (perf_history[1] as u64) + (perf_history[2] as u64) + 3
    {
        return;
    }

    println!("\nI/O perf history (KB/s) :  most_recent  <---------  least_recent ");

    let start = 3;
    let end = start + perf_history[0] as usize;
    let h_24: Vec<String> = perf_history[start..end].iter().map(|x| x.to_string()).collect();
    println!("last 24 hours : {}", h_24.join(" "));

    let start = end;
    let end = start + perf_history[1] as usize;
    let h_7: Vec<String> = perf_history[start..end].iter().map(|x| x.to_string()).collect();
    println!("last 7 days   : {}", h_7.join(" "));

    let start = end;
    let h_52: Vec<String> = perf_history[start..].iter().map(|x| x.to_string()).collect();
    println!("last 52 weeks : {}", h_52.join(" "));
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    #[cfg(target_os = "android")]
    fn test_cmp_uid_info_empty_io() {
        let u1 = UidInfo { name: "a".to_string(), ..Default::default() };
        let u2 = UidInfo { name: "b".to_string(), ..Default::default() };

        assert_eq!(cmp_uid_info(&u1, &u2), std::cmp::Ordering::Less);
    }

    #[test]
    #[cfg(target_os = "android")]
    fn test_log_console_running_uids_info_empty_io() {
        let uids = vec![UidInfo::default()];
        log_console_running_uids_info(&uids, true);
    }

    #[test]
    fn test_log_console_perf_history_invalid() {
        log_console_perf_history(&[]);
        log_console_perf_history(&[1, 2]);
        log_console_perf_history(&[-1, 0, 0]);
        log_console_perf_history(&[i32::MAX, i32::MAX, i32::MAX]);
    }
}
