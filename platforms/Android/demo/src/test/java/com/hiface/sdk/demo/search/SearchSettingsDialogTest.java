package com.hiface.sdk.demo.search;

import com.hiface.sdk.search.FaceSearchSessionConfig;
import org.junit.Test;
import static org.junit.Assert.assertEquals;

public final class SearchSettingsDialogTest {
    @Test
    public void rgbDemoUsesSdkDefaults() {
        FaceSearchSessionConfig demo = SearchSettingsDialog.demoDefaultConfig();
        FaceSearchSessionConfig sdk = FaceSearchSessionConfig.builder().build();
        assertEquals(200, demo.getSearchIntervalMillis());
        assertEquals(sdk.getSearchIntervalMillis(), demo.getSearchIntervalMillis());
        assertEquals(sdk.getMode(), demo.getMode());
        assertEquals(sdk.needsLiveness(), demo.needsLiveness());
        assertEquals(sdk.getSearchTimeoutMillis(), demo.getSearchTimeoutMillis());
    }
}
