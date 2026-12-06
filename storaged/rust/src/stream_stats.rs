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
pub struct StreamStats {
    pub sum: f64,
    pub square_sum: f64,
    pub cnt: u32,
}

impl StreamStats {
    pub fn new() -> Self {
        Self::default()
    }

    pub fn get_mean(&self) -> f64 {
        if self.cnt == 0 {
            return f64::NAN;
        }
        self.sum / (self.cnt as f64)
    }

    pub fn get_std(&self) -> f64 {
        if self.cnt == 0 {
            return f64::NAN;
        }
        let cnt_f = self.cnt as f64;
        let var = self.square_sum / cnt_f - (self.sum * self.sum) / (cnt_f * cnt_f);
        if var <= 0.0 { 0.0 } else { var.sqrt() }
    }

    pub fn add(&mut self, num: u32) {
        let num_f = num as f64;
        self.sum += num_f;
        self.square_sum += num_f * num_f;
        self.cnt += 1;
    }

    pub fn evict(&mut self, num: u32) {
        let num_f = num as f64;
        if self.cnt == 0 {
            return;
        }
        self.sum = (self.sum - num_f).max(0.0);
        self.square_sum = (self.square_sum - num_f * num_f).max(0.0);
        self.cnt -= 1;
        if self.cnt == 0 {
            self.sum = 0.0;
            self.square_sum = 0.0;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::collections::VecDeque;

    fn mean(nums: &VecDeque<u32>) -> f64 {
        if nums.is_empty() {
            return f64::NAN;
        }
        let sum: f64 = nums.iter().map(|&x| x as f64).sum();
        sum / (nums.len() as f64)
    }

    fn standard_deviation(nums: &VecDeque<u32>) -> f64 {
        if nums.is_empty() {
            return f64::NAN;
        }
        let avg = mean(nums);
        let sum: f64 = nums
            .iter()
            .map(|&x| {
                let diff = x as f64 - avg;
                diff * diff
            })
            .sum();
        (sum / (nums.len() as f64)).sqrt()
    }

    #[test]
    fn test_stream_stats() {
        let data = vec![
            8147, 9058, 1270, 9134, 6324, 975, 2785, 5469, 9575, 9649, 1576, 9706, 9572, 4854,
            8003, 1419, 4218, 9157, 7922, 9595, 6557, 357, 8491, 9340, 6787, 7577, 7431, 3922,
            6555, 1712, 7060, 318, 2769, 462, 971, 8235, 6948, 3171, 9502, 344, 4387, 3816, 7655,
            7952, 1869, 4898, 4456, 6463, 7094, 7547, 2760, 6797, 6551, 1626, 1190, 4984, 9597,
            3404, 5853, 2238, 7513, 2551, 5060, 6991, 8909, 9593, 5472, 1386, 1493, 2575, 8407,
            2543, 8143, 2435, 9293, 3500, 1966, 2511, 6160, 4733, 3517, 8308, 5853, 5497, 9172,
            2858, 7572, 7537, 3804, 5678, 759, 540, 5308, 7792, 9340, 1299, 5688, 4694, 119, 3371,
        ];
        let mut test_data = VecDeque::new();
        let mut sstats = StreamStats::new();

        for &i in &data {
            test_data.push_back(i);
            sstats.add(i);

            let expected_std = standard_deviation(&test_data);
            let expected_mean = mean(&test_data);

            if expected_std.is_nan() {
                assert!(sstats.get_std().is_nan());
            } else {
                assert_eq!(expected_std as i32, sstats.get_std() as i32);
            }
            assert_eq!(expected_mean as i32, sstats.get_mean() as i32);
        }

        for &i in &data {
            test_data.pop_front();
            sstats.evict(i);

            let expected_std = standard_deviation(&test_data);
            let expected_mean = mean(&test_data);

            if expected_std.is_nan() {
                assert!(sstats.get_std().is_nan());
            } else {
                assert_eq!(expected_std as i32, sstats.get_std() as i32);
            }
            if expected_mean.is_nan() {
                assert!(sstats.get_mean().is_nan());
            } else {
                assert_eq!(expected_mean as i32, sstats.get_mean() as i32);
            }
        }
        // All assertions passed.
    }
}
