package com.hiface.sdk.demo.search;

import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.search.FaceSearchSessionConfig;
import org.junit.Test;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

public final class SearchSettingsDialogTest {
    @Test
    public void onlyDisablingLivenessCanRequestANewAccessCheck() {
        FaceSearchSessionConfig live = SearchSettingsDialog.demoDefaultConfig();
        FaceSearchSessionConfig plain = FaceSearchSessionConfig.builder().needLiveness(false).build();
        HiFaceError denied = new HiFaceError(HiFaceErrorCode.LICENSE_UNAVAILABLE, "test", null);
        assertFalse(SearchUi.canResumeSearch(denied));
        assertTrue(SearchUi.shouldRetryWithoutLiveness(denied, live, plain));
        assertFalse(SearchUi.shouldRetryWithoutLiveness(denied, live, live));
        assertFalse(SearchUi.shouldRetryWithoutLiveness(denied, plain, live));
        assertFalse(SearchUi.shouldRetryWithoutLiveness(denied, plain, plain));
        for (HiFaceErrorCode code : new HiFaceErrorCode[] { HiFaceErrorCode.LICENSE_EXPIRED,
                HiFaceErrorCode.DEVICE_CLOCK_INVALID, HiFaceErrorCode.BUSY, HiFaceErrorCode.CLOSED }) {
            assertFalse(SearchUi.shouldRetryWithoutLiveness(new HiFaceError(code, "test", null), live, plain));
        }
    }

    @Test
    public void rgbDemoUsesSdkDefaults() {
        FaceSearchSessionConfig demo = SearchSettingsDialog.demoDefaultConfig();
        FaceSearchSessionConfig sdk = FaceSearchSessionConfig.builder().build();
        assertNull(demo.getQuality());
        assertEquals(100, demo.getSearchIntervalMillis());
        assertEquals(sdk.getSearchIntervalMillis(), demo.getSearchIntervalMillis());
        assertEquals(sdk.getMode(), demo.getMode());
        assertEquals(sdk.needsLiveness(), demo.needsLiveness());
        assertEquals(sdk.getSearchTimeoutMillis(), demo.getSearchTimeoutMillis());
    }
}
