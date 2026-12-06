/*
 * Copyright (C) 2025 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

package com.android.ota;

import static com.google.common.truth.Truth.assertThat;

import static org.junit.Assume.assumeTrue;

import com.android.tradefed.device.ITestDevice;
import com.android.tradefed.log.LogUtil;
import com.android.tradefed.testtype.DeviceJUnit4ClassRunner;
import com.android.tradefed.testtype.junit4.BaseHostJUnit4Test;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.IOException;
import java.util.Arrays;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

@RunWith(DeviceJUnit4ClassRunner.class)
public class TestRollback extends BaseHostJUnit4Test {
    private ITestDevice mDevice;

    private final String rollbackLogsPath = "/data/misc/update_engine_log/rollback_logs.txt";
    private final String rollbackIndicatorPath = "/metadata/ota/rollback-indicator";

    @Before
    public void setUp() throws Exception {
        mDevice = getDevice();
        mDevice.enableAdbRoot();
        mDevice.executeShellV2Command("rm -f " + rollbackLogsPath);
    }

    private void writeRollbackIndicator() throws Exception {
        mDevice.executeShellV2Command("touch " + rollbackIndicatorPath);
    }

    @Test
    public void testRollbackWithPstoreLogs() throws Exception {
        assumeTrue(mDevice.isAdbRoot());

        writeRollbackIndicator();
        assertThat(mDevice.doesFileExist(rollbackIndicatorPath)).isTrue();
        mDevice.executeShellV2Command("echo c > /proc/sysrq-trigger");

        mDevice.waitForDeviceOnline(300000);
        mDevice.enableAdbRoot();

        File rollbackLogsFile = tryGetRollbackLogs();

        assertThat(rollbackLogsFile).isNotNull();
    }

    private File tryGetRollbackLogs() throws Exception {
        // possible kernel console output paths to check
        // Check if the current file exists
        if (mDevice.doesFileExist(rollbackLogsPath)) {
            return mDevice.pullFile(rollbackLogsPath);
        }
        return null;
    }
}
