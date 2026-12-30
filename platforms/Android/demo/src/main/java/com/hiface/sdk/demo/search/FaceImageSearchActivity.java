package com.hiface.sdk.demo.search;

import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import com.hiface.sdk.HiFaceSdk;
import com.hiface.sdk.capture.FaceImageCapture;
import com.hiface.sdk.common.FaceRequest;
import com.hiface.sdk.common.HiFaceError;
import com.hiface.sdk.common.HiFaceErrorCode;
import com.hiface.sdk.common.HiFaceResult;
import com.hiface.sdk.demo.R;
import com.hiface.sdk.demo.comparison.FacePhotoPicker;
import com.hiface.sdk.demo.ui.DemoErrorUi;
import com.hiface.sdk.demo.ui.DemoWindowInsets;
import com.hiface.sdk.search.FaceSearchConfig;
import com.hiface.sdk.search.FaceSearchDatabase;
import com.hiface.sdk.search.FaceSearchMatch;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Multi-face image search: the SDK detects, aligns, and extracts features; the Demo queries and
 * displays each face.
 *
 * 图片多人搜索：SDK 负责检测与对齐提特征，Demo 负责逐脸查库和结果展示。
 */
public final class FaceImageSearchActivity extends AppCompatActivity {
    private final Handler main = new Handler(Looper.getMainLooper());
    // Serialize database lookups after SDK extraction; results are posted back through main.
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final ImageSearchGallery gallery =
            new ImageSearchGallery(() -> HiFaceSdk.openSearchDatabase(getApplicationContext()));
    private HiFaceSdk sdk;
    private FacePhotoPicker picker;
    private FaceRequest request;
    private PhotoView photo;
    private TextView status;
    private View loading;
    private View placeholder;
    private View strip;
    private LinearLayout crops;
    // The screen owns these thumbnail Bitmaps and recycles them when results are replaced.
    private final List<Bitmap> thumbnails = new ArrayList<>();
    // The main thread advances this token; database work checks it before publishing a photo's results.
    private volatile int generation;

    /**
     * Lightweight photo-search overlay data containing source bounds and display labels; it does not
     * retain the SDK capture payload.
     *
     * 仅保存原图位置和展示标签的轻量图片搜索叠加数据，不持有 SDK 采集负载。
     */
    static final class ResultFace {
        // The overlay needs only source coordinates; the SDK capture also holds the full aligned RGBA.
        final RectF bounds;
        String label;
        boolean matched;

        ResultFace(FaceImageCapture face) {
            bounds = new RectF(face.getX(), face.getY(), face.getX() + face.getWidth(), face.getY() + face.getHeight());
        }
    }

    @Override
    protected void onCreate(@Nullable Bundle state) {
        super.onCreate(state);
        // This screen owns the image-search SDK; destruction closes it and discards pending callbacks.
        //
        // 页面直接持有图片搜索 SDK，销毁时自动关闭并丢弃未执行回调。
        sdk = HiFaceSdk.builder(this).lifecycleOwner(this).build();
        picker = new FacePhotoPicker(this, FacePhotoPicker.IMAGE_SEARCH_MAX_DIMENSION_PX);
        setContentView(R.layout.activity_face_image_search);
        DemoWindowInsets.applyToContent(this);
        status = findViewById(R.id.imageSearchStatus);
        crops = findViewById(R.id.imageSearchCrops);
        strip = findViewById(R.id.imageSearchStrip);
        loading = findViewById(R.id.imageSearchLoading);
        placeholder = findViewById(R.id.imageSearchPlaceholder);
        FrameLayout container = findViewById(R.id.imageSearchPhoto);
        container.setClipToOutline(true);
        photo = new PhotoView();
        container.addView(photo, 0, new FrameLayout.LayoutParams(-1, -1));
        container.setOnClickListener(v -> pickPhoto());
        findViewById(R.id.backButton).setOnClickListener(v -> finish());
        findViewById(R.id.imageSearchLibrary).setOnClickListener(v ->
                startActivity(new Intent(this, FaceSearchLibraryActivity.class)));
        findViewById(R.id.imageSearchAlbum).setOnClickListener(v -> pickPhoto());
    }

    private void pickPhoto() {
        picker.pick(new FacePhotoPicker.Callback() {
            @Override
            public void onDecodeStarted() {
                worker.execute(gallery::prepare);
            }

            @Override
            public void onPicked(Bitmap bitmap) {
                load(bitmap);
            }

            @Override
            public void onError(Throwable error) {
                onPhotoReadFailed();
            }
        });
    }

    /** Keep the displayed photo and its matches when a replacement cannot be decoded. */
    void onPhotoReadFailed() {
        cancelSearch();
        loading.setVisibility(View.GONE);
        status.setText(R.string.face_compare_photo_failed);
    }

    private void cancelSearch() {
        generation++;
        if (request != null) {
            request.cancel();
            request = null;
        }
    }

    /**
     * Changing the image invalidates the previous request immediately; the SDK owns an independent
     * snapshot, so the old Bitmap can be released safely.
     *
     * 换图即让上一轮失效；SDK 持有独立快照，旧 Bitmap 可安全释放。
     */
    void load(Bitmap bitmap) {
        cancelSearch();
        int token = generation;
        clearThumbnails();
        photo.setPhoto(bitmap);
        placeholder.setVisibility(View.GONE);
        loading.setVisibility(View.VISIBLE);
        status.setText(R.string.image_search_processing);
        request = sdk.capture().facesFromBitmap(bitmap, true, extracted -> {
            if (generation != token) {
                return;
            }
            request = null;
            if (extracted.isFailure()) {
                showError(token, extracted.requireError());
                return;
            }
            List<FaceImageCapture> faces = extracted.requireValue();
            worker.execute(() -> search(faces, token));
        });
    }

    private void search(List<FaceImageCapture> faces, int token) {
        if (generation != token) {
            return;
        }
        List<ResultFace> results = new ArrayList<>();
        if (faces.isEmpty()) {
            main.post(() -> render(token, faces, results, false));
            return;
        }
        HiFaceResult<FaceSearchDatabase> opened = gallery.get();
        if (opened.isFailure()) {
            main.post(() -> showError(token, opened.requireError()));
            return;
        }
        FaceSearchDatabase db = opened.requireValue();
        HiFaceResult<Long> count = db.count(null, null);
        if (count.isFailure()) {
            gallery.close();
            main.post(() -> showError(token, count.requireError()));
            return;
        }
        for (FaceImageCapture face : faces) {
            if (generation != token) {
                return;
            }
            ResultFace result = new ResultFace(face);
            if (face.getCapture().isFailure()) {
                result.label = face.getCapture().requireError().getCode() == HiFaceErrorCode.IMAGE_FACE_TOO_SMALL
                        ? getString(R.string.image_search_face_too_small)
                        : DemoErrorUi.messageFor(this, face.getCapture().requireError());
            } else {
                // The default query returns the best match in the entire library if its score is at least 0.80.
                HiFaceResult<List<FaceSearchMatch>> found = db.search(face.getCapture().requireValue().getFeature(),
                        FaceSearchConfig.defaultConfig());
                if (found.isFailure()) {
                    result.label = DemoErrorUi.messageFor(this, found.requireError());
                } else if (found.requireValue().isEmpty()) {
                    result.label = getString(R.string.image_search_unmatched);
                } else {
                    FaceSearchMatch match = found.requireValue().get(0);
                    result.matched = true;
                    result.label = match.getEntry().getFaceId() + "," + String.format(Locale.ROOT, "%.2f",
                            match.getScore());
                }
            }
            // Build labels once for both the photo and thumbnails; never fabricate IDs or scores for errors.
            //
            // 标签只组装一次，照片和缩略图共用；错误结果不伪造 ID 或分数。
            results.add(result);
        }
        main.post(() -> render(token, faces, results, count.requireValue() == 0));
    }

    /** Labels and captures share SDK detection order. Only bounds, labels and thumbnail Bitmaps outlive this call. */
    private void render(int token, List<FaceImageCapture> captures, List<ResultFace> results, boolean emptyLibrary) {
        if (generation != token) {
            return;
        }
        loading.setVisibility(View.GONE);
        clearThumbnails();
        strip.setVisibility(results.isEmpty() ? View.GONE : View.VISIBLE);
        photo.faces = results;
        photo.invalidate();
        int matched = 0;
        for (int i = 0; i < results.size(); i++) {
            ResultFace result = results.get(i);
            if (result.matched) {
                matched++;
            }
            addThumbnail(captures.get(i), result, i);
        }
        String summary = getString(R.string.image_search_summary, results.size(), matched);
        if (results.isEmpty()) {
            summary = getString(R.string.image_search_no_faces);
        } else if (emptyLibrary) {
            summary += "\n" + getString(R.string.image_search_empty_library);
        }
        status.setText(summary);
        photo.setContentDescription(summary);
    }

    private void showError(int token, HiFaceError error) {
        if (generation != token) {
            return;
        }
        loading.setVisibility(View.GONE);
        status.setText(DemoErrorUi.messageFor(this, error));
    }

    private void addThumbnail(FaceImageCapture capture, ResultFace result, int index) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER);
        card.setPadding(dp(8), dp(8), dp(8), dp(6));
        card.setBackgroundResource(R.drawable.bg_image_search_card);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(dp(112), -2);
        params.setMarginEnd(dp(10));
        ImageView image = new ImageView(this);
        if (capture.getCapture().isSuccess()) {
            Bitmap crop = capture.getCapture().requireValue().getAlignedFace();
            thumbnails.add(crop);
            image.setImageBitmap(crop);
        } else {
            image.setImageResource(R.drawable.ic_search_person);
            image.setImageTintList(
                    android.content.res.ColorStateList.valueOf(getColor(R.color.content_text_secondary)));
        }
        card.addView(image, new LinearLayout.LayoutParams(dp(72), dp(72)));
        TextView label = new TextView(this);
        label.setText(result.label);
        label.setTextSize(11);
        label.setTextColor(getColor(R.color.content_text));
        label.setGravity(Gravity.CENTER);
        label.setMaxLines(2);
        label.setEllipsize(TextUtils.TruncateAt.END);
        label.setPadding(0, dp(6), 0, 0);
        card.addView(label, new LinearLayout.LayoutParams(-1, dp(34)));
        card.setOnClickListener(v -> {
            photo.selected = index;
            photo.invalidate();
            for (int i = 0; i < crops.getChildCount(); i++) {
                crops.getChildAt(i).setBackgroundResource(
                        i == index ? R.drawable.bg_image_search_secondary : R.drawable.bg_image_search_card);
            }
        });
        crops.addView(card, params);
    }

    private int dp(int n) {
        return Math.round(n * getResources().getDisplayMetrics().density);
    }

    private void clearThumbnails() {
        crops.removeAllViews();
        strip.setVisibility(View.GONE);
        for (Bitmap bitmap : thumbnails) {
            bitmap.recycle();
        }
        thumbnails.clear();
    }

    @Override
    public void onTrimMemory(int level) {
        super.onTrimMemory(level);
        // Opening the system picker may hide the activity. Keep the gallery across that transition.
        if (!worker.isShutdown() && level >= TRIM_MEMORY_RUNNING_LOW && level != TRIM_MEMORY_UI_HIDDEN) {
            worker.execute(gallery::close);
        }
    }

    @Override
    protected void onDestroy() {
        cancelSearch();
        picker.close();
        worker.execute(gallery::close);
        worker.shutdown();
        clearThumbnails();
        photo.setPhoto(null);
        super.onDestroy();
    }

    /**
     * Own the displayed source Bitmap and draw/select its per-face results in fitted image coordinates.
     * Replacing the photo clears old selection and releases the previous bitmap.
     *
     * 持有原图 Bitmap，在适配后的图像坐标中绘制并选择逐脸结果；换图清除旧选择并释放上一张位图。
     */
    private final class PhotoView extends View {
        Bitmap bitmap;
        List<ResultFace> faces = new ArrayList<>();
        int selected = -1;
        final RectF destination = new RectF();
        final TextPaint paint = new TextPaint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);

        PhotoView() {
            super(FaceImageSearchActivity.this);
        }

        void setPhoto(Bitmap value) {
            Bitmap previous = bitmap;
            bitmap = value;
            faces = new ArrayList<>();
            selected = -1;
            setContentDescription(null);
            invalidate();
            if (previous != null) {
                previous.recycle();
            }
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            if (bitmap == null) {
                return;
            }
            // Display the image with aspect-fit; boxes and labels share the same scale and padding offsets without
            // changing source coordinates.
            //
            // 图片按 aspect-fit 展示，框和标签共用同一缩放与留白偏移，不改变原图坐标。
            float scale = Math.min(getWidth() / (float) bitmap.getWidth(), getHeight() / (float) bitmap.getHeight());
            float x = (getWidth() - bitmap.getWidth() * scale) / 2;
            float y = (getHeight() - bitmap.getHeight() * scale) / 2;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(Color.WHITE);
            destination.set(x, y, x + bitmap.getWidth() * scale, y + bitmap.getHeight() * scale);
            canvas.drawBitmap(bitmap, null, destination, paint);
            for (int i = 0; i < faces.size(); i++) {
                ResultFace result = faces.get(i);
                RectF source = result.bounds;
                destination.set(x + source.left * scale, y + source.top * scale,
                        x + source.right * scale, y + source.bottom * scale);
                paint.setColor(result.matched ? Color.rgb(32, 185, 70) : Color.rgb(207, 126, 20));
                paint.setStyle(Paint.Style.STROKE);
                paint.setStrokeWidth(dp(i == selected ? 4 : 2));
                canvas.drawRect(destination, paint);
                paint.setStyle(Paint.Style.FILL);
                paint.setTextSize(dp(10));
                float maxLabelWidth = Math.min(getWidth() - dp(12), Math.max(destination.width(), dp(96)));
                String label = TextUtils.ellipsize(result.label, paint, maxLabelWidth, TextUtils.TruncateAt.END)
                        .toString();
                float labelWidth = paint.measureText(label);
                float labelX = Math.max(dp(4), Math.min(destination.left, getWidth() - labelWidth - dp(8)));
                float labelY = Math.max(dp(16), destination.top);
                paint.setColor(0xCC111111);
                canvas.drawRect(labelX, labelY - dp(16), labelX + labelWidth + dp(8), labelY, paint);
                paint.setColor(Color.WHITE);
                canvas.drawText(label, labelX + dp(4), labelY - dp(4), paint);
            }
        }
    }
}
