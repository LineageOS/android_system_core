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

#[derive(Default, Debug, Clone, PartialEq)]
pub struct IoStats {
    pub rchar: u64,
    pub wchar: u64,
    pub read_bytes: u64,
    pub write_bytes: u64,
    pub fsync: u64,
}

#[derive(Default, Debug, Clone, PartialEq)]
pub struct TaskInfo {
    pub comm: String,
    pub pid: i32,
    pub io: [IoStats; 2], // elements: FOREGROUND and BACKGROUND
}

#[derive(Default, Debug, Clone, PartialEq)]
pub struct UidInfo {
    pub uid: u32,
    pub name: String,
    pub io: [IoStats; 2], // elements: FOREGROUND and BACKGROUND
    pub tasks: Vec<TaskInfo>,
}

pub fn split_cpp_style<'a>(s: &'a str, delimiters: &str) -> Vec<&'a str> {
    if delimiters.is_empty() {
        log::error!("split_cpp_style called with empty delimiters");
        return vec![s];
    }
    s.split(delimiters).collect()
}

pub fn parse_uint<T: std::str::FromStr>(s: &str) -> Option<T> {
    s.trim().parse::<T>().ok()
}

pub fn parse_int<T: std::str::FromStr + std::cmp::PartialOrd + Copy>(
    s: &str,
    min: T,
    max: T,
) -> Option<T> {
    let val = s.trim().parse::<T>().ok()?;
    if val < min || val > max {
        return None;
    }
    Some(val)
}

fn parse_io_stats_fields(fields: &[&str]) -> Option<[IoStats; 2]> {
    if fields.len() < 10 {
        return None;
    }
    let io_fg = IoStats {
        rchar: parse_uint(fields[0])?,
        wchar: parse_uint(fields[1])?,
        read_bytes: parse_uint(fields[2])?,
        write_bytes: parse_uint(fields[3])?,
        fsync: parse_uint(fields[8])?,
    };
    let io_bg = IoStats {
        rchar: parse_uint(fields[4])?,
        wchar: parse_uint(fields[5])?,
        read_bytes: parse_uint(fields[6])?,
        write_bytes: parse_uint(fields[7])?,
        fsync: parse_uint(fields[9])?,
    };
    Some([io_fg, io_bg])
}

impl UidInfo {
    pub fn parse_uid_io_stats(&mut self, s: &str) -> bool {
        let fields = split_cpp_style(s, " ");
        if fields.len() < 11 {
            return false;
        }

        let mut parse_internal = || -> Option<()> {
            let uid: u32 = parse_uint(fields[0])?;
            let io = parse_io_stats_fields(&fields[1..11])?;
            self.uid = uid;
            self.io = io;
            Some(())
        };

        parse_internal().is_some()
    }
}

impl TaskInfo {
    pub fn parse_task_io_stats(&mut self, s: &str) -> bool {
        let fields = split_cpp_style(s, ",");
        let size = fields.len();
        if size < 13 {
            return false;
        }

        let mut parse_internal = || -> Option<()> {
            let pid: i32 = parse_int(fields[size - 11], i32::MIN, i32::MAX)?;
            let io = parse_io_stats_fields(&fields[(size - 10)..size])?;
            self.pid = pid;
            self.io = io;
            self.comm = fields[1..(size - 11)].join(",");
            Some(())
        };

        parse_internal().is_some()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn test_split_cpp_style() {
        assert_eq!(split_cpp_style("a b c", " "), vec!["a", "b", "c"]);
        assert_eq!(split_cpp_style("a  b", " "), vec!["a", "", "b"]);
        assert_eq!(split_cpp_style("a,b,c", ","), vec!["a", "b", "c"]);
        assert_eq!(split_cpp_style("a,b,c", ", "), vec!["a,b,c"]);
        assert_eq!(split_cpp_style("a , b", ", "), vec!["a ", "b"]);
    }

    #[test]
    fn test_parse_uint() {
        assert_eq!(parse_uint::<u64>("0"), Some(0));
        assert_eq!(parse_uint::<u64>("123"), Some(123));
        assert_eq!(parse_uint::<u32>("  123  "), Some(123));
        assert_eq!(parse_uint::<u64>("-1"), None);
        assert_eq!(parse_uint::<u64>("abc"), None);
        assert_eq!(parse_uint::<u64>("12a"), None);
        assert_eq!(parse_uint::<u64>("+10"), Some(10));
    }

    #[test]
    fn test_parse_int() {
        assert_eq!(parse_int::<i64>("0", i64::MIN, i64::MAX), Some(0));
        assert_eq!(parse_int::<i64>("123", i64::MIN, i64::MAX), Some(123));
        assert_eq!(parse_int::<i64>("-123", i64::MIN, i64::MAX), Some(-123));
        assert_eq!(parse_int::<i64>("+123", i64::MIN, i64::MAX), Some(123));
        assert_eq!(parse_int::<i64>("  -10  ", i64::MIN, i64::MAX), Some(-10));
        assert_eq!(parse_int::<i64>("100", 0, 50), None);
        assert_eq!(parse_int::<i64>("-10", 0, 50), None);
        assert_eq!(parse_int::<i64>("abc", i64::MIN, i64::MAX), None);
    }

    #[test]
    fn test_parse_uid_io_stats() {
        let line = "1000 1 2 3 4 5 6 7 8 9 10";
        let mut u = UidInfo::default();
        assert!(u.parse_uid_io_stats(line));
        assert_eq!(u.uid, 1000);
        assert_eq!(u.io[0].rchar, 1);
        assert_eq!(u.io[1].fsync, 10);

        let line_short = "1000 1 2 3 4";
        let mut u2 = UidInfo::default();
        assert!(!u2.parse_uid_io_stats(line_short));
    }

    #[test]
    fn test_parse_task_io_stats() {
        let line = "task,my_comm,1234,1,2,3,4,5,6,7,8,9,10";
        let mut t = TaskInfo::default();
        assert!(t.parse_task_io_stats(line));
        assert_eq!(t.comm, "my_comm");
        assert_eq!(t.pid, 1234);
        assert_eq!(t.io[0].rchar, 1);
        assert_eq!(t.io[1].fsync, 10);

        let line_comm_comma = "task,my,awesome,comm,1234,1,2,3,4,5,6,7,8,9,10";
        let mut t2 = TaskInfo::default();
        assert!(t2.parse_task_io_stats(line_comm_comma));
        assert_eq!(t2.comm, "my,awesome,comm");
    }
}
