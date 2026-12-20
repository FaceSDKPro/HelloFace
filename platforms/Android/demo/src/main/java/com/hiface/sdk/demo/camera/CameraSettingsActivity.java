package com.hiface.sdk.demo.camera;

import android.os.Bundle;
import android.util.Log;
import android.view.View;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.Spinner;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import androidx.appcompat.widget.SwitchCompat;
import androidx.camera.core.CameraInfo;
import androidx.camera.core.ZoomState;
import androidx.camera.lifecycle.ProcessCameraProvider;
import androidx.core.content.ContextCompat;
import com.google.common.util.concurrent.ListenableFuture;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.ui.DemoWindowInsets;
import java.text.DecimalFormat;
import java.util.List;
import java.util.concurrent.ExecutionException;

/**
 * Device settings shared by Demo camera screens; changes save automatically.
 *
 * Demo 相机页面共用的设备设置，修改后自动保存。
 */
public final class CameraSettingsActivity extends AppCompatActivity {
    private static final int[] RESOLUTION_IDS = {
            R.id.cameraResolutionDefault, R.id.cameraResolutionMedium, R.id.cameraResolutionHigh
    };
    private static final int[] RESOLUTION_LABELS = {
            R.string.camera_settings_default, R.string.camera_settings_medium, R.string.camera_settings_high
    };

    @Override
    protected void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_camera_settings);
        DemoWindowInsets.applyToContent(this);
        findViewById(R.id.backButton).setOnClickListener(view -> finish());

        CameraSettings settings = CameraSettings.load();
        RadioGroup resolution = findViewById(R.id.cameraResolution);
        SwitchCompat mirror = findViewById(R.id.cameraMirrorCoordinates);
        for (CameraResolutions.Tier tier : CameraResolutions.Tier.values()) {
            int index = tier.ordinal();
            RadioButton option = resolution.findViewById(RESOLUTION_IDS[index]);
            option.setText(getString(RESOLUTION_LABELS[index], tier.size.getWidth(), tier.size.getHeight()));
        }
        // Leave the radio group unchecked until the user has a saved override.
        if (settings.resolution != null) {
            resolution.check(RESOLUTION_IDS[settings.resolution.ordinal()]);
        }
        mirror.setChecked(settings.mirrorCoordinates);

        resolution.setOnCheckedChangeListener((group, checkedId) -> {
            for (CameraResolutions.Tier tier : CameraResolutions.Tier.values()) {
                if (checkedId == RESOLUTION_IDS[tier.ordinal()]) {
                    CameraSettings.setResolution(tier);
                    break;
                }
            }
        });
        mirror.setOnCheckedChangeListener((button, checked) -> CameraSettings.setMirrorCoordinates(checked));
        bindDefaultCamera();
        bindZoomPresets();
    }

    private void bindDefaultCamera() {
        findViewById(R.id.cameraDefaultLensSettings).setVisibility(View.VISIBLE);
        RadioGroup facing = findViewById(R.id.cameraDefaultLens);
        facing.check(CameraSettings.prefersBackCamera() ? R.id.cameraDefaultBack : R.id.cameraDefaultFront);
        facing.setOnCheckedChangeListener((group, checkedId) -> {
            if (checkedId == R.id.cameraDefaultFront || checkedId == R.id.cameraDefaultBack) {
                CameraSettings.setPrefersBackCamera(checkedId == R.id.cameraDefaultBack);
                bindZoomPresets();
            }
        });
    }

    private void bindZoomPresets() {
        View controls = findViewById(R.id.cameraZoomSettings);
        controls.setVisibility(View.GONE);
        ListenableFuture<ProcessCameraProvider> provider = ProcessCameraProvider.getInstance(this);
        provider.addListener(() -> {
            if (isFinishing() || isDestroyed()) return;
            try {
                CameraInfo camera = CameraPreviewFragment.chooseCamera(provider.get().getAvailableCameraInfos());
                ZoomState state = CameraPreviewFragment.zoomState(camera);
                if (state != null) {
                    showZoomPresets(state.getMinZoomRatio(), state.getMaxZoomRatio());
                    controls.setVisibility(View.VISIBLE);
                }
            } catch (InterruptedException error) {
                Thread.currentThread().interrupt();
            } catch (ExecutionException | RuntimeException error) {
                Log.w("CameraSettings", "Unable to read camera zoom limits", error);
            }
        }, ContextCompat.getMainExecutor(this));
    }

    private void showZoomPresets(float min, float max) {
        Spinner zoom = findViewById(R.id.cameraZoomPreset);
        float target = CameraSettings.boundedZoom(CameraSettings.zoomRatio(), min, max);
        List<Float> presets = CameraSettings.zoomPresets(min, max, target);
        int selected = presets.indexOf(target);
        DecimalFormat format = new DecimalFormat("0.0##");
        String[] labels = new String[presets.size()];
        for (int i = 0; i < presets.size(); i++) {
            labels[i] = getString(R.string.camera_zoom_ratio, format.format(presets.get(i)));
        }
        ArrayAdapter<String> adapter = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, labels);
        adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        zoom.setOnItemSelectedListener(null);
        zoom.setAdapter(adapter);
        zoom.setSelection(selected, false);
        zoom.setEnabled(presets.size() > 1);
        zoom.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            private int previous = selected;

            @Override
            public void onItemSelected(AdapterView<?> parent, View view, int position, long id) {
                // Binding a narrower lens must not overwrite the preferred zoom for the other lens.
                if (position != previous) {
                    previous = position;
                    CameraSettings.setZoomRatio(presets.get(position));
                }
            }

            @Override
            public void onNothingSelected(AdapterView<?> parent) {
            }
        });
    }
}
