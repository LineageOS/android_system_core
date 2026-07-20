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

use crate::disk_stats::DiskStats;

#[derive(Default, Debug, Clone, PartialEq)]
pub struct StorageInfoSummary {
    pub eol: u16,
    pub lifetime_a: u16,
    pub lifetime_b: u16,
    pub version: String,
}

pub trait HealthInterface: Send + Sync {
    fn get_disk_stats(&self) -> Result<Vec<DiskStats>, String>;
    fn get_storage_info(&self) -> Result<StorageInfoSummary, String>;
}

#[cfg(target_os = "android")]
pub struct HealthService {
    service: binder::Strong<
        dyn android_hardware_health::aidl::android::hardware::health::IHealth::IHealth,
    >,
}

#[cfg(target_os = "android")]
impl HealthService {
    pub fn new(
        service: binder::Strong<
            dyn android_hardware_health::aidl::android::hardware::health::IHealth::IHealth,
        >,
    ) -> Self {
        Self { service }
    }
}

#[cfg(target_os = "android")]
impl HealthInterface for HealthService {
    fn get_disk_stats(&self) -> Result<Vec<DiskStats>, String> {
        let hal_stats =
            self.service.getDiskStats().map_err(|e| format!("getDiskStats failed: {:?}", e))?;

        let mut ts = libc::timespec { tv_sec: 0, tv_nsec: 0 };
        // SAFETY: clock_gettime is a standard libc function and passing a valid pointer to timespec is safe.
        if unsafe { libc::clock_gettime(libc::CLOCK_BOOTTIME, &mut ts) } != 0 {
            return Err("clock_gettime failed".to_string());
        }
        let end_time = (ts.tv_sec as u64) * 1000 + (ts.tv_nsec as u64) / 1_000_000;

        let mut stats = Vec::new();
        for src in hal_stats {
            let dst = DiskStats {
                read_ios: src.reads as u64,
                read_merges: src.readMerges as u64,
                read_sectors: src.readSectors as u64,
                read_ticks: src.readTicks as u64,
                write_ios: src.writes as u64,
                write_merges: src.writeMerges as u64,
                write_sectors: src.writeSectors as u64,
                write_ticks: src.writeTicks as u64,
                io_in_flight: src.ioInFlight as u64,
                io_ticks: src.ioTicks as u64,
                io_in_queue: src.ioInQueue as u64,
                end_time,
                counter: 1,
                io_avg: src.ioInFlight as f64,
                ..Default::default()
            };
            stats.push(dst);
        }
        Ok(stats)
    }

    fn get_storage_info(&self) -> Result<StorageInfoSummary, String> {
        let hal_infos =
            self.service.getStorageInfo().map_err(|e| format!("getStorageInfo failed: {:?}", e))?;

        if hal_infos.is_empty() {
            return Err("getStorageInfo returned empty list".to_string());
        }

        let src = &hal_infos[0];
        Ok(StorageInfoSummary {
            eol: src.eol as u16,
            lifetime_a: src.lifetimeA as u16,
            lifetime_b: src.lifetimeB as u16,
            version: src.version.clone(),
        })
    }
}
