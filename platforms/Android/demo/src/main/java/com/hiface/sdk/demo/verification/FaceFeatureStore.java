package com.hiface.sdk.demo.verification;

import android.content.Context;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import com.hiface.sdk.demo.HiFaceDemoApplication;
import com.hiface.sdk.demo.storage.FacePhotoStore;
import com.hiface.sdk.search.FaceFeatureFormat;
import com.tencent.mmkv.MMKV;
import java.util.ArrayList;
import java.util.Collections;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Objects;
import java.util.Set;

/**
 * Demo-only encrypted 1:1 Face ID/feature key-value storage, outside the SDK API.
 *
 * Demo 专用的1:1 加密 Face ID/特征 Key-Value 存储；不属于 SDK API。
 */
public final class FaceFeatureStore {
    // HF1 contains no model identity; store references by feature space and display only the current space
    // after model changes.
    //
    // HF1 本身不携带模型身份；按特征空间分开保存，换模型后只展示当前空间的参考特征。
    private static final String ORDER_KEY = "face:" + FaceFeatureFormat.FEATURE_SPACE_ID;
    private static final String KEY_PREFIX = ORDER_KEY + ":";
    private static final String PENDING_REMOVAL = "delete-" + ORDER_KEY;
    private final MMKV mmkv = HiFaceDemoApplication.getMMKV();

    // Saving an existing normalized ID replaces its 1:1 reference feature.
    public boolean save(@NonNull String faceId, @NonNull String feature) {
        String normalizedId = normalize(faceId);
        if (normalizedId.isEmpty() || feature.trim().isEmpty()) {
            return false;
        }
        synchronized (mmkv) {
            if (normalizedId.equals(mmkv.decodeString(PENDING_REMOVAL, null))) {
                return false;
            }
            Set<String> ids = readOrder();
            String key = KEY_PREFIX + normalizedId;
            if (!mmkv.encode(key, feature)) {
                return false;
            }
            if (ids.add(normalizedId) && !mmkv.encode(ORDER_KEY, ids)) {
                mmkv.removeValueForKey(key);
                return false;
            }
            return true;
        }
    }

    @Nullable
    public String getFeature(@NonNull String faceId) {
        String normalizedId = normalize(faceId);
        synchronized (mmkv) {
            return !normalizedId.equals(mmkv.decodeString(PENDING_REMOVAL, null)) && readOrder().contains(normalizedId)
                    ? mmkv.decodeString(KEY_PREFIX + normalizedId, null) : null;
        }
    }

    public boolean remove(Context context, @NonNull String faceId) {
        String normalizedId = normalize(faceId);
        synchronized (mmkv) {
            if (normalizedId.isEmpty() || !finishPendingRemoval(context) || !mmkv.encode(PENDING_REMOVAL, normalizedId)) {
                return false;
            }
            mmkv.sync();
            return finishPendingRemoval(context);
        }
    }

    // Replay an interrupted removal even if the index or the feature was already updated.
    public boolean finishPendingRemoval(Context context) {
        synchronized (mmkv) {
            String id = mmkv.decodeString(PENDING_REMOVAL, null);
            if (id == null) return true;
            if (!FacePhotoStore.REFERENCE.remove(context, id)) return false;
            mmkv.removeValueForKey(KEY_PREFIX + id);
            Set<String> ids = readOrder();
            if (mmkv.containsKey(KEY_PREFIX + id) || (ids.remove(id) && !mmkv.encode(ORDER_KEY, ids))) {
                return false;
            }
            mmkv.sync();
            mmkv.removeValueForKey(PENDING_REMOVAL);
            mmkv.sync();
            return true;
        }
    }

    // MMKV writes the set in iteration order. Decode into the same ordered type on every read.
    private Set<String> readOrder() {
        return mmkv.decodeStringSet(ORDER_KEY, new LinkedHashSet<>(), LinkedHashSet.class);
    }

    @NonNull
    public List<String> getFaceIds() {
        List<String> ids = new ArrayList<>(readOrder());
        Collections.reverse(ids);
        return ids;
    }

    private static String normalize(String faceId) {
        return Objects.requireNonNull(faceId, "faceId").trim();
    }
}
