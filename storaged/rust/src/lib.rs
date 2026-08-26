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

#![allow(missing_docs)]

pub mod disk_stats;
pub mod health;
pub mod stream_stats;
pub mod uid_io_stats;
pub mod utils;

pub use disk_stats::{DiskStats, DiskStatsMonitor};
#[cfg(target_os = "android")]
pub use health::HealthService;
pub use health::{HealthInterface, StorageInfoSummary};
pub use stream_stats::StreamStats;
pub use utils::log_console_perf_history;
#[cfg(target_os = "android")]
pub use utils::{cmp_uid_info, log_console_running_uids_info, sort_running_uids_info};
