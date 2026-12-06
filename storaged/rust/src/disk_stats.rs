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

use crate::health::HealthInterface;
use crate::stream_stats::StreamStats;
use std::collections::VecDeque;
use std::path::Path;
use std::sync::Arc;

#[derive(Default, Debug, Clone)]
pub struct DiskStats {
    pub read_ios: u64,
    pub read_merges: u64,
    pub read_sectors: u64,
    pub read_ticks: u64,
    pub write_ios: u64,
    pub write_merges: u64,
    pub write_sectors: u64,
    pub write_ticks: u64,
    pub io_in_flight: u64,
    pub io_ticks: u64,
    pub io_in_queue: u64,

    pub start_time: u64,
    pub end_time: u64,
    pub counter: u32,
    pub io_avg: f64,
}

impl PartialEq for DiskStats {
    fn eq(&self, other: &Self) -> bool {
        self.read_ios == other.read_ios
            && self.read_merges == other.read_merges
            && self.read_sectors == other.read_sectors
            && self.read_ticks == other.read_ticks
            && self.write_ios == other.write_ios
            && self.write_merges == other.write_merges
            && self.write_sectors == other.write_sectors
            && self.write_ticks == other.write_ticks
            // skips io_in_flight
            && self.io_ticks == other.io_ticks
            && self.io_in_queue == other.io_in_queue
    }
}

impl std::ops::Sub for &DiskStats {
    type Output = DiskStats;

    fn sub(self, rhs: Self) -> Self::Output {
        DiskStats {
            read_ios: self.read_ios.wrapping_sub(rhs.read_ios),
            read_merges: self.read_merges.wrapping_sub(rhs.read_merges),
            read_sectors: self.read_sectors.wrapping_sub(rhs.read_sectors),
            read_ticks: self.read_ticks.wrapping_sub(rhs.read_ticks),
            write_ios: self.write_ios.wrapping_sub(rhs.write_ios),
            write_merges: self.write_merges.wrapping_sub(rhs.write_merges),
            write_sectors: self.write_sectors.wrapping_sub(rhs.write_sectors),
            write_ticks: self.write_ticks.wrapping_sub(rhs.write_ticks),
            io_in_flight: self.io_in_flight, // use current value
            io_ticks: self.io_ticks.wrapping_sub(rhs.io_ticks),
            io_in_queue: self.io_in_queue.wrapping_sub(rhs.io_in_queue),
            start_time: self.start_time,
            end_time: self.end_time,
            counter: self.counter,
            io_avg: self.io_avg,
        }
    }
}

impl std::ops::AddAssign<&DiskStats> for DiskStats {
    fn add_assign(&mut self, rhs: &DiskStats) {
        self.read_ios = self.read_ios.wrapping_add(rhs.read_ios);
        self.read_merges = self.read_merges.wrapping_add(rhs.read_merges);
        self.read_sectors = self.read_sectors.wrapping_add(rhs.read_sectors);
        self.read_ticks = self.read_ticks.wrapping_add(rhs.read_ticks);
        self.write_ios = self.write_ios.wrapping_add(rhs.write_ios);
        self.write_merges = self.write_merges.wrapping_add(rhs.write_merges);
        self.write_sectors = self.write_sectors.wrapping_add(rhs.write_sectors);
        self.write_ticks = self.write_ticks.wrapping_add(rhs.write_ticks);
        // skips io_in_flight
        self.io_ticks = self.io_ticks.wrapping_add(rhs.io_ticks);
        self.io_in_queue = self.io_in_queue.wrapping_add(rhs.io_in_queue);
    }
}

#[derive(Default, Debug, Clone, Copy, PartialEq)]
pub struct DiskPerf {
    pub read_perf: u32,
    pub read_ios: u32,
    pub write_perf: u32,
    pub write_ios: u32,
    pub queue: u32,
}

impl DiskPerf {
    pub fn is_zero(&self) -> bool {
        self.read_perf == 0
            && self.read_ios == 0
            && self.write_perf == 0
            && self.write_ios == 0
            && self.queue == 0
    }
}

pub struct Istream<'a> {
    s: &'a str,
    cursor: usize,
    fail: bool,
}

impl<'a> Istream<'a> {
    pub fn new(s: &'a str) -> Self {
        Self { s, cursor: 0, fail: false }
    }

    pub fn is_fail(&self) -> bool {
        self.fail
    }

    fn skip_whitespace(&mut self) {
        let bytes = self.s.as_bytes();
        while self.cursor < bytes.len() && bytes[self.cursor].is_ascii_whitespace() {
            self.cursor += 1;
        }
    }

    pub fn next_u64(&mut self) -> u64 {
        if self.fail {
            return 0;
        }
        self.skip_whitespace();
        let bytes = self.s.as_bytes();
        if self.cursor >= bytes.len() {
            self.fail = true;
            return 0;
        }

        let mut neg = false;
        if bytes[self.cursor] == b'-' {
            neg = true;
            self.cursor += 1;
        } else if bytes[self.cursor] == b'+' {
            self.cursor += 1;
        }

        if self.cursor >= bytes.len() || !bytes[self.cursor].is_ascii_digit() {
            self.fail = true;
            return 0;
        }

        let mut val: u128 = 0;
        let mut overflow = false;
        while self.cursor < bytes.len() && bytes[self.cursor].is_ascii_digit() {
            if !overflow {
                val = val * 10 + (bytes[self.cursor] - b'0') as u128;
                if val > u64::MAX as u128 {
                    overflow = true;
                }
            }
            self.cursor += 1;
        }

        if overflow {
            self.fail = true;
            return u64::MAX;
        }

        let abs_val = val as u64;
        if neg { abs_val.wrapping_neg() } else { abs_val }
    }
}

impl DiskStats {
    pub fn is_zero(&self) -> bool {
        self.read_ios == 0
            && self.write_ios == 0
            && self.io_in_flight == 0
            && self.io_ticks == 0
            && self.io_in_queue == 0
    }

    pub fn parse(&mut self, buffer: &str, end_time_ms: u64) {
        let mut stream = Istream::new(buffer);
        let mut temp_stats = [0u64; 11];
        for slot in &mut temp_stats {
            *slot = stream.next_u64();
        }

        self.read_ios = temp_stats[0];
        self.read_merges = temp_stats[1];
        self.read_sectors = temp_stats[2];
        self.read_ticks = temp_stats[3];
        self.write_ios = temp_stats[4];
        self.write_merges = temp_stats[5];
        self.write_sectors = temp_stats[6];
        self.write_ticks = temp_stats[7];
        self.io_in_flight = temp_stats[8];
        self.io_ticks = temp_stats[9];
        self.io_in_queue = temp_stats[10];

        self.start_time = 0;
        self.end_time = end_time_ms;
        self.counter = 1;
        self.io_avg = self.io_in_flight as f64;
    }

    pub fn parse_from_file(&mut self, disk_stats_path: &str) -> bool {
        if let Ok(buffer) = std::fs::read_to_string(disk_stats_path) {
            let mut ts = libc::timespec { tv_sec: 0, tv_nsec: 0 };
            // SAFETY: clock_gettime is a standard libc function and passing a valid pointer to timespec is safe.
            let ret = unsafe { libc::clock_gettime(libc::CLOCK_BOOTTIME, &mut ts) };
            if ret < 0 {
                return false;
            }
            let end_time_ms = (ts.tv_sec as u64) * 1000 + (ts.tv_nsec as u64) / 1_000_000;
            self.parse(&buffer, end_time_ms);
            true
        } else {
            false
        }
    }
}

pub const SECTOR_SIZE: u64 = 512;
pub const SEC_TO_MSEC: u64 = 1000;

pub fn get_disk_perf(stats: &DiskStats) -> DiskPerf {
    let mut perf = DiskPerf::default();

    let io_ticks = stats.io_ticks as u128;
    if io_ticks > 0 {
        let read_ticks = stats.read_ticks as u128;
        if read_ticks > 0 {
            if let Some(divisor) = read_ticks.checked_mul(io_ticks) {
                if divisor != 0 {
                    let sector_size = SECTOR_SIZE as u128;
                    let read_sectors = stats.read_sectors as u128;
                    let io_in_queue = stats.io_in_queue as u128;
                    let sec_to_msec = SEC_TO_MSEC as u128;
                    let read_ios = stats.read_ios as u128;

                    if let Some(num) = sector_size
                        .checked_mul(read_sectors)
                        .and_then(|p| p.checked_mul(io_in_queue))
                    {
                        perf.read_perf = ((num.saturating_add(divisor >> 1)) / divisor) as u32;
                    }
                    if let Some(num) =
                        sec_to_msec.checked_mul(read_ios).and_then(|p| p.checked_mul(io_in_queue))
                    {
                        perf.read_ios = ((num.saturating_add(divisor >> 1)) / divisor) as u32;
                    }
                }
            }
        }
        let write_ticks = stats.write_ticks as u128;
        if write_ticks > 0 {
            if let Some(divisor) = write_ticks.checked_mul(io_ticks) {
                if divisor != 0 {
                    let sector_size = SECTOR_SIZE as u128;
                    let write_sectors = stats.write_sectors as u128;
                    let io_in_queue = stats.io_in_queue as u128;
                    let sec_to_msec = SEC_TO_MSEC as u128;
                    let write_ios = stats.write_ios as u128;

                    if let Some(num) = sector_size
                        .checked_mul(write_sectors)
                        .and_then(|p| p.checked_mul(io_in_queue))
                    {
                        perf.write_perf = ((num.saturating_add(divisor >> 1)) / divisor) as u32;
                    }
                    if let Some(num) =
                        sec_to_msec.checked_mul(write_ios).and_then(|p| p.checked_mul(io_in_queue))
                    {
                        perf.write_ios = ((num.saturating_add(divisor >> 1)) / divisor) as u32;
                    }
                }
            }
        }
        let io_in_queue = stats.io_in_queue as u128;
        perf.queue = ((io_in_queue.saturating_add(io_ticks >> 1)) / io_ticks) as u32;
    }
    perf
}

pub fn get_inc_disk_stats(prev: &DiskStats, curr: &DiskStats) -> DiskStats {
    let mut inc = curr - prev;
    inc.start_time = prev.end_time;
    inc.end_time = curr.end_time;
    inc.io_avg = curr.io_avg;
    inc.counter = 1;
    inc
}

pub fn add_disk_stats(src: &DiskStats, dst: &mut DiskStats) {
    if dst.end_time != 0 && dst.end_time != src.start_time {
        log::warn!(
            "Two dis-continuous periods of diskstats are added. dst end with {}, src start with {}",
            dst.end_time,
            src.start_time
        );
    }

    *dst += src;

    dst.io_in_flight = src.io_in_flight;
    if dst.counter + src.counter > 0 {
        dst.io_avg = ((dst.io_avg * dst.counter as f64) + (src.io_avg * src.counter as f64))
            / (dst.counter + src.counter) as f64;
    }
    dst.counter += src.counter;
    dst.end_time = src.end_time;
    if dst.start_time == 0 {
        dst.start_time = src.start_time;
    }
}

pub struct MonitorStats {
    pub read_perf: StreamStats,
    pub read_ios: StreamStats,
    pub write_perf: StreamStats,
    pub write_ios: StreamStats,
    pub queue: StreamStats,
}

pub struct DiskStatsMonitor {
    pub disk_stats_path: Option<String>,
    pub previous: DiskStats,
    pub accumulate: DiskStats,
    pub m_accumulate_pub: DiskStats,
    pub m_stall: bool,
    pub m_buffer: VecDeque<DiskPerf>,
    pub m_stats: MonitorStats,
    pub m_valid: bool,
    pub m_window: u32,
    pub m_sigma: f64,
    pub m_mean: DiskPerf,
    pub m_std: DiskPerf,
    pub health_service: Option<Arc<dyn HealthInterface>>,
}

impl DiskStatsMonitor {
    pub fn new(
        health_service: Option<Arc<dyn HealthInterface>>,
        window_size: u32,
        sigma: f64,
    ) -> Self {
        let disk_stats_path = if health_service.is_some() {
            None
        } else {
            let mmc_path = "/sys/block/mmcblk0/stat";
            let sda_path = "/sys/block/sda/stat";
            if Path::new(mmc_path).exists() {
                Some(mmc_path.to_string())
            } else if Path::new(sda_path).exists() {
                Some(sda_path.to_string())
            } else {
                None
            }
        };

        Self {
            disk_stats_path,
            previous: DiskStats::default(),
            accumulate: DiskStats::default(),
            m_accumulate_pub: DiskStats::default(),
            m_stall: false,
            m_buffer: VecDeque::new(),
            m_stats: MonitorStats {
                read_perf: StreamStats::new(),
                read_ios: StreamStats::new(),
                write_perf: StreamStats::new(),
                write_ios: StreamStats::new(),
                queue: StreamStats::new(),
            },
            m_valid: false,
            m_window: window_size,
            m_sigma: sigma,
            m_mean: DiskPerf::default(),
            m_std: DiskPerf::default(),
            health_service,
        }
    }

    pub fn enabled(&self) -> bool {
        self.health_service.is_some() || self.disk_stats_path.is_some()
    }

    pub fn update_mean(&mut self) {
        if !self.m_valid {
            log::warn!("update_mean called when disk stats are invalid");
            return;
        }
        self.m_mean.read_perf = self.m_stats.read_perf.get_mean() as u32;
        self.m_mean.read_ios = self.m_stats.read_ios.get_mean() as u32;
        self.m_mean.write_perf = self.m_stats.write_perf.get_mean() as u32;
        self.m_mean.write_ios = self.m_stats.write_ios.get_mean() as u32;
        self.m_mean.queue = self.m_stats.queue.get_mean() as u32;
    }

    pub fn update_std(&mut self) {
        if !self.m_valid {
            log::warn!("update_std called when disk stats are invalid");
            return;
        }
        self.m_std.read_perf = self.m_stats.read_perf.get_std() as u32;
        self.m_std.read_ios = self.m_stats.read_ios.get_std() as u32;
        self.m_std.write_perf = self.m_stats.write_perf.get_std() as u32;
        self.m_std.write_ios = self.m_stats.write_ios.get_std() as u32;
        self.m_std.queue = self.m_stats.queue.get_std() as u32;
    }

    pub fn add(&mut self, perf: &DiskPerf) {
        self.m_stats.read_perf.add(perf.read_perf);
        self.m_stats.read_ios.add(perf.read_ios);
        self.m_stats.write_perf.add(perf.write_perf);
        self.m_stats.write_ios.add(perf.write_ios);
        self.m_stats.queue.add(perf.queue);
    }

    pub fn evict(&mut self, perf: &DiskPerf) {
        self.m_stats.read_perf.evict(perf.read_perf);
        self.m_stats.read_ios.evict(perf.read_ios);
        self.m_stats.write_perf.evict(perf.write_perf);
        self.m_stats.write_ios.evict(perf.write_ios);
        self.m_stats.queue.evict(perf.queue);
    }

    pub fn detect(&self, perf: &DiskPerf) -> bool {
        (perf.queue as f64 >= self.m_mean.queue as f64 + self.m_sigma * self.m_std.queue as f64)
            && ((perf.read_perf as f64)
                < self.m_mean.read_perf as f64 - self.m_sigma * self.m_std.read_perf as f64)
            && ((perf.write_perf as f64)
                < self.m_mean.write_perf as f64 - self.m_sigma * self.m_std.write_perf as f64)
    }

    pub fn update_with_stats(&mut self, curr: &DiskStats) {
        let inc = get_inc_disk_stats(&self.previous, curr);
        add_disk_stats(&inc, &mut self.m_accumulate_pub);

        let perf = get_disk_perf(&inc);

        self.add(&perf);
        self.m_buffer.push_back(perf);
        if self.m_buffer.len() > self.m_window as usize {
            if let Some(front) = self.m_buffer.pop_front() {
                self.evict(&front);
            }
            self.m_valid = true;
        }

        if self.m_valid {
            assert_eq!(self.m_buffer.len(), self.m_window as usize);
            self.update_mean();
            self.update_std();
            if self.detect(&perf) {
                self.m_stall = true;
                add_disk_stats(&inc, &mut self.accumulate);
            } else {
                if self.m_stall {
                    self.m_stall = false;
                    self.accumulate = DiskStats::default();
                }
            }
        }

        self.previous = curr.clone();
    }

    pub fn update(&mut self) {
        let mut curr = DiskStats::default();
        if let Some(ref service) = self.health_service {
            if let Ok(stats) = service.get_disk_stats() {
                if !stats.is_empty() {
                    curr = stats[0].clone();
                } else {
                    return;
                }
            } else {
                return;
            }
        } else if let Some(ref path) = self.disk_stats_path {
            if !curr.parse_from_file(path) {
                return;
            }
        } else {
            return;
        }

        self.update_with_stats(&curr);
    }

    pub fn publish(&mut self) {
        self.m_accumulate_pub = DiskStats::default();
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::sync::Mutex;

    const MMC_DISK_STATS_PATH: &str = "/sys/block/mmcblk0/stat";
    const SDA_DISK_STATS_PATH: &str = "/sys/block/sda/stat";

    fn get_disk_stats_path() -> Option<&'static str> {
        if Path::new(MMC_DISK_STATS_PATH).exists() {
            Some(MMC_DISK_STATS_PATH)
        } else if Path::new(SDA_DISK_STATS_PATH).exists() {
            Some(SDA_DISK_STATS_PATH)
        } else {
            None
        }
    }
    use crate::health::StorageInfoSummary;

    struct Lcg {
        state: u32,
    }
    impl Lcg {
        fn new(seed: u32) -> Self {
            Self { state: seed }
        }
        fn next_f64(&mut self) -> f64 {
            self.state = self.state.wrapping_mul(1664525).wrapping_add(1013904223);
            (self.state as f64) / (u32::MAX as f64)
        }
        fn next_range(&mut self, min: f64, max: f64) -> f64 {
            min + self.next_f64() * (max - min)
        }
    }

    #[test]
    fn test_istream_emulator() {
        let mut stream = Istream::new("0 123   456");
        assert_eq!(stream.next_u64(), 0);
        assert!(!stream.is_fail());
        assert_eq!(stream.next_u64(), 123);
        assert!(!stream.is_fail());
        assert_eq!(stream.next_u64(), 456);
        assert!(!stream.is_fail());

        let mut stream = Istream::new("+789 -1 -5");
        assert_eq!(stream.next_u64(), 789);
        assert_eq!(stream.next_u64(), u64::MAX);
        assert_eq!(stream.next_u64(), u64::MAX - 4);
        assert!(!stream.is_fail());

        let mut stream = Istream::new("123a 456");
        assert_eq!(stream.next_u64(), 123);
        assert!(!stream.is_fail());
        assert_eq!(stream.next_u64(), 0);
        assert!(stream.is_fail());
        assert_eq!(stream.next_u64(), 0);

        let mut stream = Istream::new("0x10");
        assert_eq!(stream.next_u64(), 0);
        assert!(!stream.is_fail());
        assert_eq!(stream.next_u64(), 0);
        assert!(stream.is_fail());

        let mut stream = Istream::new("18446744073709551616 123");
        assert_eq!(stream.next_u64(), u64::MAX);
        assert!(stream.is_fail());
        assert_eq!(stream.next_u64(), 0);
    }

    #[test]
    fn test_disk_stats_parse() {
        let buffer = "1 2 3 4 5 6 7 8 9 10 11";
        let mut stats = DiskStats::default();
        stats.parse(buffer, 12345);

        assert_eq!(stats.read_ios, 1);
        assert_eq!(stats.read_merges, 2);
        assert_eq!(stats.read_sectors, 3);
        assert_eq!(stats.read_ticks, 4);
        assert_eq!(stats.write_ios, 5);
        assert_eq!(stats.write_merges, 6);
        assert_eq!(stats.write_sectors, 7);
        assert_eq!(stats.write_ticks, 8);
        assert_eq!(stats.io_in_flight, 9);
        assert_eq!(stats.io_ticks, 10);
        assert_eq!(stats.io_in_queue, 11);

        assert_eq!(stats.start_time, 0);
        assert_eq!(stats.end_time, 12345);
        assert_eq!(stats.counter, 1);
        assert_eq!(stats.io_avg, 9.0);

        let buffer_short = "10 20 30";
        let mut stats_short = DiskStats::default();
        stats_short.parse(buffer_short, 54321);
        assert_eq!(stats_short.read_ios, 10);
        assert_eq!(stats_short.read_merges, 20);
        assert_eq!(stats_short.read_sectors, 30);
        assert_eq!(stats_short.read_ticks, 0);
        assert_eq!(stats_short.end_time, 54321);
    }

    #[test]
    fn test_retvals() {
        let mut stats = DiskStats::default();
        let path = get_disk_stats_path();
        if path.is_none() {
            return;
        }
        let disk_stats_path = path.unwrap();

        assert!(stats.parse_from_file(disk_stats_path));
        let old_stats = stats.clone();

        let wrong_path = "/this/is/wrong";
        assert!(!stats.parse_from_file(wrong_path));
        assert_eq!(stats, old_stats);
    }

    #[test]
    #[allow(clippy::needless_range_loop)]
    fn test_disk_stats_incremental() {
        let mut stats = DiskStats::default();
        let path = get_disk_stats_path();
        if path.is_none() {
            return;
        }
        let disk_stats_path = path.unwrap();
        assert!(stats.parse_from_file(disk_stats_path));

        assert!(
            stats.read_ios > 0
                || stats.read_merges > 0
                || stats.read_sectors > 0
                || stats.read_ticks > 0
                || stats.write_ios > 0
                || stats.write_merges > 0
                || stats.write_sectors > 0
                || stats.write_ticks > 0
                || stats.io_ticks > 0
                || stats.io_in_queue > 0
        );

        let mut base = DiskStats::default();
        let mut tmp = DiskStats::default();
        let mut curr = DiskStats::default();
        let mut acc = DiskStats::default();
        let mut inc = [
            DiskStats::default(),
            DiskStats::default(),
            DiskStats::default(),
            DiskStats::default(),
            DiskStats::default(),
        ];

        for i in 0..5 {
            assert!(curr.parse_from_file(disk_stats_path));
            if i == 0 {
                base = curr.clone();
                tmp = curr.clone();
                std::thread::sleep(std::time::Duration::from_millis(10));
                continue;
            }
            inc[i] = get_inc_disk_stats(&tmp, &curr);
            add_disk_stats(&inc[i], &mut acc);
            tmp = curr.clone();
            std::thread::sleep(std::time::Duration::from_millis(10));
        }
        let overall_inc = get_inc_disk_stats(&base, &curr);
        assert_eq!(overall_inc, acc);
    }

    fn disk_perf_multiply(perf: DiskPerf, mul: f64) -> DiskPerf {
        DiskPerf {
            read_perf: (perf.read_perf as f64 * mul) as u32,
            read_ios: (perf.read_ios as f64 * mul) as u32,
            write_perf: (perf.write_perf as f64 * mul) as u32,
            write_ios: (perf.write_ios as f64 * mul) as u32,
            queue: (perf.queue as f64 * mul) as u32,
        }
    }

    fn disk_stats_add(stats1: DiskStats, stats2: DiskStats) -> DiskStats {
        DiskStats {
            read_ios: stats1.read_ios + stats2.read_ios,
            read_merges: stats1.read_merges + stats2.read_merges,
            read_sectors: stats1.read_sectors + stats2.read_sectors,
            read_ticks: stats1.read_ticks + stats2.read_ticks,
            write_ios: stats1.write_ios + stats2.write_ios,
            write_merges: stats1.write_merges + stats2.write_merges,
            write_sectors: stats1.write_sectors + stats2.write_sectors,
            write_ticks: stats1.write_ticks + stats2.write_ticks,
            io_in_flight: stats1.io_in_flight + stats2.io_in_flight,
            io_ticks: stats1.io_ticks + stats2.io_ticks,
            io_in_queue: stats1.io_in_queue + stats2.io_in_queue,
            start_time: stats1.start_time,
            end_time: stats1.end_time + stats2.end_time,
            counter: stats1.counter,
            io_avg: stats1.io_avg,
        }
    }

    fn expect_increasing(stats1: &DiskStats, stats2: &DiskStats) {
        assert!(stats1.read_ios <= stats2.read_ios);
        assert!(stats1.read_merges <= stats2.read_merges);
        assert!(stats1.read_sectors <= stats2.read_sectors);
        assert!(stats1.read_ticks <= stats2.read_ticks);
        assert!(stats1.write_ios <= stats2.write_ios);
        assert!(stats1.write_merges <= stats2.write_merges);
        assert!(stats1.write_sectors <= stats2.write_sectors);
        assert!(stats1.write_ticks <= stats2.write_ticks);
        assert!(stats1.io_ticks <= stats2.io_ticks);
        assert!(stats1.io_in_queue <= stats2.io_in_queue);

        assert!(
            stats1.read_ios < stats2.read_ios
                || stats1.read_merges < stats2.read_merges
                || stats1.read_sectors < stats2.read_sectors
                || stats1.read_ticks < stats2.read_ticks
                || stats1.write_ios < stats2.write_ios
                || stats1.write_merges < stats2.write_merges
                || stats1.write_sectors < stats2.write_sectors
                || stats1.write_ticks < stats2.write_ticks
                || stats1.io_ticks < stats2.io_ticks
                || stats1.io_in_queue < stats2.io_in_queue
        );
    }

    struct MockHealth {
        stats: Mutex<Vec<DiskStats>>,
    }
    impl HealthInterface for MockHealth {
        fn get_disk_stats(&self) -> Result<Vec<DiskStats>, String> {
            Ok(self.stats.lock().unwrap().clone())
        }
        fn get_storage_info(&self) -> Result<StorageInfoSummary, String> {
            Ok(StorageInfoSummary::default())
        }
    }

    #[test]
    fn test_disk_stats_monitor() {
        let mock_health = Arc::new(MockHealth { stats: Mutex::new(vec![DiskStats::default()]) });

        let mut dsm_detect = DiskStatsMonitor::new(Some(mock_health.clone()), 5, 1.0);
        assert!(dsm_detect.enabled());

        let norm_perf = DiskPerf {
            read_perf: 10 * 1024,
            read_ios: 50,
            write_perf: 5 * 1024,
            write_ios: 25,
            queue: 5,
        };

        let mut lcg = Lcg::new(42);

        for i in 0..dsm_detect.m_window {
            let perf = disk_perf_multiply(norm_perf, lcg.next_range(0.8, 1.2));
            dsm_detect.add(&perf);
            dsm_detect.m_buffer.push_back(perf);
            assert_eq!(dsm_detect.m_buffer.len(), (i + 1) as usize);
        }

        dsm_detect.m_valid = true;
        dsm_detect.update_mean();
        dsm_detect.update_std();

        let mut i = 0.0;
        while i < 2.0 * dsm_detect.m_sigma {
            let mut test_perf = DiskPerf::default();
            let test_mean = dsm_detect.m_mean;
            let test_std = dsm_detect.m_std;

            test_perf.read_perf =
                (test_mean.read_perf as f64 - i * test_std.read_perf as f64) as u32;
            test_perf.read_ios = (test_mean.read_ios as f64 - i * test_std.read_ios as f64) as u32;
            test_perf.write_perf =
                (test_mean.write_perf as f64 - i * test_std.write_perf as f64) as u32;
            test_perf.write_ios =
                (test_mean.write_ios as f64 - i * test_std.write_ios as f64) as u32;
            test_perf.queue = (test_mean.queue as f64 + i * test_std.queue as f64) as u32;

            assert_eq!(i > dsm_detect.m_sigma, dsm_detect.detect(&test_perf));
            i += 0.5;
        }

        let mut dsm_acc = DiskStatsMonitor::new(Some(mock_health.clone()), 5, 1.0);
        let norm_inc = DiskStats {
            read_ios: 200,
            read_merges: 0,
            read_sectors: 200,
            read_ticks: 200,
            write_ios: 100,
            write_merges: 0,
            write_sectors: 100,
            write_ticks: 100,
            io_in_flight: 0,
            io_ticks: 600,
            io_in_queue: 300,
            start_time: 0,
            end_time: 100,
            counter: 0,
            io_avg: 0.0,
        };

        let stall_inc = DiskStats {
            read_ios: 200,
            read_merges: 0,
            read_sectors: 20,
            read_ticks: 200,
            write_ios: 100,
            write_merges: 0,
            write_sectors: 10,
            write_ticks: 100,
            io_in_flight: 0,
            io_ticks: 600,
            io_in_queue: 1200,
            start_time: 0,
            end_time: 100,
            counter: 0,
            io_avg: 0.0,
        };

        let mut stats_base = DiskStats::default();
        let loop_size = 100;
        for i in 0..loop_size {
            stats_base = disk_stats_add(stats_base, norm_inc.clone());
            dsm_acc.update_with_stats(&stats_base);
            assert_eq!(dsm_acc.m_valid, i >= dsm_acc.m_window);
            assert!(!dsm_acc.m_stall);
        }

        stats_base = disk_stats_add(stats_base, stall_inc);
        dsm_acc.update_with_stats(&stats_base);
        assert!(dsm_acc.m_valid);
        assert!(dsm_acc.m_stall);

        for _ in 0..10 {
            stats_base = disk_stats_add(stats_base, norm_inc.clone());
            dsm_acc.update_with_stats(&stats_base);
            assert!(dsm_acc.m_valid);
            assert!(!dsm_acc.m_stall);
        }

        let mut stats_seq = Vec::new();
        let mut curr_stats = DiskStats::default();
        for _ in 0..10 {
            curr_stats = disk_stats_add(curr_stats, norm_inc.clone());
            stats_seq.push(curr_stats.clone());
        }

        let seq_idx = Arc::new(Mutex::new(0));
        let seq_idx_clone = seq_idx.clone();
        let stats_seq_clone = stats_seq.clone();

        let mock_health_seq = Arc::new(MockHealthSeq {
            callback: Box::new(move || {
                let mut idx = seq_idx_clone.lock().unwrap();
                if *idx < stats_seq_clone.len() {
                    let ret = stats_seq_clone[*idx].clone();
                    *idx += 1;
                    Ok(vec![ret])
                } else {
                    Ok(vec![stats_seq_clone.last().unwrap().clone()])
                }
            }),
        });

        let mut dsm_update = DiskStatsMonitor::new(Some(mock_health_seq), 5, 1.0);
        dsm_update.update();
        let mut stats_prev = dsm_update.previous.clone();

        for _ in 1..10 {
            dsm_update.update();
            expect_increasing(&stats_prev, &dsm_update.previous);
            stats_prev = dsm_update.previous.clone();
        }
    }

    #[test]
    fn test_get_disk_perf_overflow_and_zero_divisor() {
        let stats = DiskStats {
            read_ios: u32::MAX as u64,
            read_sectors: u32::MAX as u64,
            read_ticks: u32::MAX as u64,
            write_ios: u32::MAX as u64,
            write_sectors: u32::MAX as u64,
            write_ticks: u32::MAX as u64,
            io_ticks: u32::MAX as u64,
            io_in_queue: u32::MAX as u64,
            ..Default::default()
        };

        let perf = get_disk_perf(&stats);
        assert!(perf.read_perf > 0 || perf.read_ios > 0);

        let stats_zero = DiskStats { io_ticks: 0, read_ticks: 100, ..Default::default() };
        let perf_zero = get_disk_perf(&stats_zero);
        assert_eq!(perf_zero, DiskPerf::default());
    }

    #[test]
    fn test_get_disk_perf_partial_ticks() {
        // Test when read_ticks > 0 but write_ticks == 0
        let stats_read_only = DiskStats {
            read_ios: 10,
            read_sectors: 100,
            read_ticks: 50,
            write_ios: 10,
            write_sectors: 100,
            write_ticks: 0, // no write ticks
            io_ticks: 100,
            io_in_queue: 200,
            ..Default::default()
        };
        let perf_read_only = get_disk_perf(&stats_read_only);
        assert!(perf_read_only.read_perf > 0);
        assert!(perf_read_only.read_ios > 0);
        assert_eq!(perf_read_only.write_perf, 0);
        assert_eq!(perf_read_only.write_ios, 0);

        // Test when write_ticks > 0 but read_ticks == 0
        let stats_write_only = DiskStats {
            read_ios: 10,
            read_sectors: 100,
            read_ticks: 0, // no read ticks
            write_ios: 10,
            write_sectors: 100,
            write_ticks: 50,
            io_ticks: 100,
            io_in_queue: 200,
            ..Default::default()
        };
        let perf_write_only = get_disk_perf(&stats_write_only);
        assert_eq!(perf_write_only.read_perf, 0);
        assert_eq!(perf_write_only.read_ios, 0);
        assert!(perf_write_only.write_perf > 0);
        assert!(perf_write_only.write_ios > 0);
    }

    struct MockHealthSeq {
        callback: Box<dyn Fn() -> Result<Vec<DiskStats>, String> + Send + Sync>,
    }
    impl HealthInterface for MockHealthSeq {
        fn get_disk_stats(&self) -> Result<Vec<DiskStats>, String> {
            (self.callback)()
        }
        fn get_storage_info(&self) -> Result<StorageInfoSummary, String> {
            Ok(StorageInfoSummary::default())
        }
    }
}
